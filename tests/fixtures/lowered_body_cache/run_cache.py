#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Lowered-body cache end to end (REPLAN R8).

Each case elaborates one design twice in a fresh workspace: the first run
fills the workspace's lowered-body cache, the second replays every group it
filled.  Both elaborations must write the same design (its tables compared
row by row, so the order concurrent payload writers insert chunks in does
not count) and simulate to the same result.  The SystemVerilog case then
edits a package constant: the edited unit's bodies must not be replayed
from the old cache, and the result must follow the edit.  The VHDL case
recompiles a package the design does not use, after which every group still
replays (an entry depends only on its own units, REPLAN R8h), then edits a
package whose constant the groups' package body uses, and then that package
body, after each of which none replays.
"""

import argparse
import hashlib
import struct
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

FIXTURES = Path(__file__).resolve().parent
PROFILE = re.compile(r"fsim-profile: lowered-body-cache (.*)")
RESULT = re.compile(r"RESULT [^\n]*")


def run(fsim, workspace, *args, profile=False):
    env = dict(os.environ)
    env.pop("FSIM_PROFILE_PHASES", None)
    if profile:
        env["FSIM_PROFILE_PHASES"] = "1"
    completed = subprocess.run(
        [fsim, *args], cwd=workspace, env=env, text=True,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
    if completed.returncode != 0:
        raise SystemExit(
            f"fsim {' '.join(args)} failed ({completed.returncode}):\n"
            + completed.stdout)
    return completed.stdout


def cache_counts(output):
    match = PROFILE.search(output)
    if match is None:
        raise SystemExit("no lowered-body-cache profile line:\n" + output)
    counts = {}
    for part in re.findall(r"(\[[^\]]+\]|\w+)=(\d+)", match.group(1)):
        counts[part[0].strip("[]")] = int(part[1])
    return counts


def container_contents(path):
    """The meta properties and payloads of an fsim container file (schema 2,
    src/artifact/container_format.hpp): header, chunks, index, footer."""
    data = path.read_bytes()
    if data[:8] != b"FSIMART\0" or data[-8:] != b"FSIMEND\0":
        raise SystemExit(f"{path} is not an fsim container")
    index_offset, index_size, _ = struct.unpack_from("<QQQ", data, len(data) - 32)
    index = memoryview(data)[index_offset:index_offset + index_size]
    at = 0

    def u64():
        nonlocal at
        (value,) = struct.unpack_from("<Q", index, at)
        at += 8
        return value

    def string():
        nonlocal at
        size = u64()
        value = bytes(index[at:at + size])
        at += size
        return value

    meta = [(string(), string()) for _ in range(u64())]
    payloads = []
    for _ in range(u64()):
        name = string()
        u64()  # size
        string()  # checksum
        extents = [(u64(), u64()) for _ in range(u64())]
        payloads.append((name, b"".join(data[offset:offset + length]
                                        for offset, length in extents)))
    return meta, payloads


def design_digest(workspace):
    design = workspace / ".fsim" / "snapshots" / "default.fsimdesign"
    meta, payloads = container_contents(design)
    digest = hashlib.sha256()
    for key, value in meta:
        digest.update(repr(("meta", key, value)).encode())
    for name, payload in payloads:
        digest.update(repr(("payload", name,
                            hashlib.sha256(payload).hexdigest())).encode())
    return digest.hexdigest()


MAGIC = b"fsim lowered bodies v3\n"


def fnv64(data):
    """An entry's checksum over its key and its bytes after the checksum
    (application_lowered_body_store.cpp)."""
    value = 0xcbf29ce484222325
    for byte in data:
        value = ((value ^ byte) * 0x00000100000001b3) & 0xFFFFFFFFFFFFFFFF
    return value


def cache_checksums(workspace):
    """The checksums the cache file records, by unit name."""
    data = (workspace / ".fsim" / "cache" / "lowered-bodies.fsimcache").read_bytes()
    at = len(MAGIC)

    def text(bytes_, at):
        (size,) = struct.unpack_from("<Q", bytes_, at)
        return bytes_[at + 8:at + 8 + size], at + 8 + size

    _, at = text(data, at)
    result = {}
    while at < len(data):
        _, at = text(data, at)
        payload, at = text(data, at)
        payload = payload[8:]  # the entry's checksum
        (count,) = struct.unpack_from("<Q", payload, 0)
        inner = 8
        for _ in range(count):
            unit, inner = text(payload, inner)
            checksum, inner = text(payload, inner)
            result[unit.split(b"\x1f")[2].decode().lower()] = checksum
    return result


def cache_validity(workspace):
    """Each cached entry's units (their names), read from the cache file:
    magic, identity, then (key, payload) texts; a payload begins with its
    checksum, then its units and their checksums
    (application_lowered_body_store.cpp)."""
    data = (workspace / ".fsim" / "cache" / "lowered-bodies.fsimcache").read_bytes()
    check(data.startswith(MAGIC), "cache file magic")
    at = len(MAGIC)

    def text(bytes_, at):
        (size,) = struct.unpack_from("<Q", bytes_, at)
        return bytes_[at + 8:at + 8 + size], at + 8 + size

    _, at = text(data, at)
    entries = []
    while at < len(data):
        _, at = text(data, at)
        payload, at = text(data, at)
        payload = payload[8:]  # the entry's checksum
        (count,) = struct.unpack_from("<Q", payload, 0)
        inner = 8
        names = set()
        for _ in range(count):
            unit, inner = text(payload, inner)
            checksum, inner = text(payload, inner)
            # A logical unit key: library, kind, name, secondary name.
            fields = unit.split(b"\x1f")
            # Every unit of the workspace is checked by its checksum.
            check(checksum or fields[0].lower() in (b"std", b"ieee"),
                  f"cache entry unit without a checksum: {unit!r}")
            names.add(fields[2].decode().lower())
        entries.append(names)
    return entries


def change_recorded_checksum(workspace, name):
    """Rewrites the checksum the cache file records for unit `name` in
    every entry, as if that unit alone had changed since the fill."""
    path = workspace / ".fsim" / "cache" / "lowered-bodies.fsimcache"
    data = path.read_bytes()
    magic = MAGIC

    def text(bytes_, at):
        (size,) = struct.unpack_from("<Q", bytes_, at)
        return bytes_[at + 8:at + 8 + size], at + 8 + size

    def put(value):
        return struct.pack("<Q", len(value)) + value

    identity, at = text(data, len(magic))
    output = magic + put(identity)
    changed = 0
    while at < len(data):
        key, at = text(data, at)
        payload, at = text(data, at)
        payload = payload[8:]  # the entry's checksum
        (count,) = struct.unpack_from("<Q", payload, 0)
        inner = 8
        units = b""
        for _ in range(count):
            unit, inner = text(payload, inner)
            checksum, inner = text(payload, inner)
            if unit.split(b"\x1f")[2].decode().lower() == name:
                checksum = b"0" * len(checksum)
                changed += 1
            units += put(unit) + put(checksum)
        body = payload[:8] + units + payload[inner:]
        output += put(key) + put(struct.pack("<Q", fnv64(key + body)) + body)
    check(changed > 0, f"no cache entry depends on {name}")
    path.write_bytes(output)


def corrupt_entry(workspace):
    """Changes a byte in the middle of the cache file's first entry (one
    the decoder could read: only the entry's checksum finds it)."""
    path = workspace / ".fsim" / "cache" / "lowered-bodies.fsimcache"
    data = bytearray(path.read_bytes())
    (size,) = struct.unpack_from("<Q", data, len(MAGIC))
    at = len(MAGIC) + 8 + size
    (key_size,) = struct.unpack_from("<Q", data, at)
    at += 8 + key_size
    (payload_size,) = struct.unpack_from("<Q", data, at)
    data[at + 8 + payload_size // 2] ^= 0x5A
    path.write_bytes(bytes(data))


def uncached(fsim, workspace, *top):
    """The design and result of `top` elaborated without the cache file,
    which is then put back."""
    path = workspace / ".fsim" / "cache" / "lowered-bodies.fsimcache"
    kept = path.read_bytes()
    path.unlink()
    counts, digest, result = elaborate(fsim, workspace, *top)
    check(counts.get("loaded") == 0, f"{top}: uncached run loaded entries: {counts}")
    path.write_bytes(kept)
    return digest, result


def elaborate(fsim, workspace, *top):
    output = run(fsim, workspace, "elaborate", "-q", *top, profile=True)
    counts = cache_counts(output)
    digest = design_digest(workspace)
    result = RESULT.findall(run(fsim, workspace, "simulate"))
    return counts, digest, result


def check(condition, message):
    if not condition:
        raise SystemExit(message)


def fill_then_replay(fsim, workspace, top):
    filled, first_digest, first_result = elaborate(fsim, workspace, top)
    check(filled.get("filled", 0) > 0 and filled.get("loaded") == 0,
          f"{top}: first elaboration filled nothing: {filled}")
    check(first_result, f"{top}: no RESULT line")
    # Every group these fixtures lower can be cached: package objects,
    # a protected object and a constant's storage included, and storage a
    # body makes at its first use (a protected object's heap, a package
    # file's support storage, a subprogram variable's protected object).
    refused = {key: value for key, value in filled.items()
               if key.startswith("refused")}
    check(not refused, f"{top}: groups refused: {refused}")
    replayed, second_digest, second_result = elaborate(fsim, workspace, top)
    check(replayed.get("loaded") == filled["filled"]
          and replayed.get("replayed") == filled["filled"]
          and replayed.get("added", 0) == 0,
          f"{top}: second elaboration did not replay every group "
          f"(first {filled}, second {replayed})")
    check(second_digest == first_digest,
          f"{top}: the replayed design differs from the filled one")
    check(second_result == first_result,
          f"{top}: simulation differs after replay: "
          f"{first_result} vs {second_result}")
    return first_result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--fsim", required=True)
    parser.add_argument("--workspace-parent", required=True)
    arguments = parser.parse_args()
    parent = Path(arguments.workspace_parent)
    parent.mkdir(parents=True, exist_ok=True)

    workspace = Path(tempfile.mkdtemp(prefix="lowered-body-vhdl.", dir=parent))
    try:
        for name in ("dep_pkg.vhd", "calc_pkg.vhd", "tb.vhd", "other_pkg.vhd"):
            shutil.copy(FIXTURES / name, workspace / name)
        run(arguments.fsim, workspace, "compile", "-q", "--standard", "2008",
            "dep_pkg.vhd", "calc_pkg.vhd", "tb.vhd", "other_pkg.vhd")
        result = fill_then_replay(arguments.fsim, workspace, "work.tb")
        check(result == ["RESULT total=30 ticks=8 counter=7 pair=8 stack=11 local=8"],
              f"vhdl: {result}")
        # The replayed package file writes what the filled one did.
        log = workspace / "cache_log.txt"
        check(log.exists() and log.read_text() == "30\n",
              f"vhdl: package file after replay: "
              f"{log.read_text() if log.exists() else 'missing'!r}")
        filled = elaborate(arguments.fsim, workspace, "work.tb")[0]["loaded"]
        # Every entry depends on the package its package body uses and
        # not on one the design does not use (REPLAN R8h closure).
        entries = cache_validity(workspace)
        check(entries and all("dep_pkg" in names and "calc_pkg" in names
                              and "other_pkg" not in names
                              for names in entries),
              f"vhdl: entry dependencies: {entries}")
        # A package the design does not use is recompiled: every group
        # still replays.
        other = workspace / "other_pkg.vhd"
        other.write_text(other.read_text().replace(
            "constant Z : integer := 1;", "constant Z : integer := 2;"))
        run(arguments.fsim, workspace, "compile", "-q", "--standard", "2008",
            "other_pkg.vhd")
        counts, _, result = elaborate(arguments.fsim, workspace, "work.tb")
        check(counts.get("replayed") == filled
              and counts.get("missed unit changed", 0) == 0,
              f"vhdl: an unrelated recompile dropped cached groups: {counts}")
        check(result == ["RESULT total=30 ticks=8 counter=7 pair=8 stack=11 local=8"],
              f"vhdl after an unrelated recompile: {result}")
        # A changed byte in an entry is found by its checksum: the entry is
        # reported (FSIM-CACHE-0002), dropped and lowered again; the next
        # elaboration replays every group again (audit F9).
        corrupt_entry(workspace)
        output = run(arguments.fsim, workspace, "elaborate", "-q", "work.tb",
                     profile=True)
        counts = cache_counts(output)
        check("FSIM-CACHE-0002" in output
              and counts.get("entry unreadable") == 1
              and counts.get("replayed") == filled - 1,
              f"vhdl: a corrupt entry was not dropped: {counts}\n{output}")
        check(RESULT.findall(run(arguments.fsim, workspace, "simulate"))
              == ["RESULT total=30 ticks=8 counter=7 pair=8 stack=11 local=8"],
              "vhdl after a corrupt entry")
        counts = elaborate(arguments.fsim, workspace, "work.tb")[0]
        check(counts.get("replayed") == filled
              and counts.get("entry unreadable", 0) == 0,
              f"vhdl: the corrupt entry was kept: {counts}")
        # The testbench is edited where no caller's context changes (a
        # comment): every group still replays (F-BF-R8-CALLER-DEPS).
        bench = workspace / "tb.vhd"
        bench.write_text(bench.read_text() + "-- edited\n")
        run(arguments.fsim, workspace, "compile", "-q", "--standard", "2008", "tb.vhd")
        counts, digest, result = elaborate(arguments.fsim, workspace, "work.tb")
        check(counts.get("replayed") == filled,
              f"vhdl: a testbench comment dropped cached groups: {counts}")
        check(uncached(arguments.fsim, workspace, "work.tb") == (digest, result),
              "vhdl: tb after a comment edit differs from its elaboration without the cache")
        # Only the used package's checksum differs from the fill's (the
        # cache file rewritten; nothing recompiled): no entry replays.
        change_recorded_checksum(workspace, "dep_pkg")
        counts, _, result = elaborate(arguments.fsim, workspace, "work.tb")
        check(counts.get("replayed", 0) == 0
              and counts.get("missed unit changed", 0) == filled,
              f"vhdl: entries replayed although a unit they use changed: {counts}")
        check(result == ["RESULT total=30 ticks=8 counter=7 pair=8 stack=11 local=8"],
              f"vhdl after the checksum change: {result}")
        # A package the groups' package body uses is edited: the bodies
        # depending on it are lowered again, never replayed.
        dependency = workspace / "dep_pkg.vhd"
        dependency.write_text(dependency.read_text().replace(
            "constant M : integer := 1;", "constant M : integer := 2;"))
        # (Its dependents are analyzed again, IEEE 1076-2008 13.5.)
        run(arguments.fsim, workspace, "compile", "-q", "--standard", "2008",
            "dep_pkg.vhd", "calc_pkg.vhd", "tb.vhd")
        counts, _, result = elaborate(arguments.fsim, workspace, "work.tb")
        check(counts.get("missed unit changed", 0) > 0,
              f"vhdl: bodies depending on an edited package replayed: {counts}")
        check(result == ["RESULT total=60 ticks=8 counter=7 pair=8 stack=11 local=8"],
              f"vhdl after the dependency edit: {result}")
        # The package body the groups come from is edited: none replays.
        package = workspace / "calc_pkg.vhd"
        text = package.read_text()
        check("return x + PAIR.a + PAIR.b;" in text, "vhdl fixture changed")
        package.write_text(text.replace("return x + PAIR.a + PAIR.b;",
                                        "return x + PAIR.a + PAIR.b + 1;"))
        run(arguments.fsim, workspace, "compile", "-q", "--standard", "2008",
            "calc_pkg.vhd", "tb.vhd")
        counts, _, result = elaborate(arguments.fsim, workspace, "work.tb")
        check(counts.get("replayed", 0) == 0
              and counts.get("missed unit changed", 0) > 0,
              f"vhdl: bodies of an edited package were replayed: {counts}")
        check(result == ["RESULT total=60 ticks=8 counter=7 pair=9 stack=11 local=8"],
              f"vhdl after the package edit: {result}")
        # A setting that changes lowering (a diagnostic loop-unroll limit)
        # is part of every entry's key: nothing filled without it is
        # replayed under it, and the entries of both settings are kept
        # (audit F2, F12, X1).
        filled = elaborate(arguments.fsim, workspace, "work.tb")[0].get("filled", 0)
        filled = elaborate(arguments.fsim, workspace, "work.tb")[0].get("replayed", 0)
        check(filled > 0, "vhdl: nothing replayed before the setting change")
        os.environ["FSIM_VHDL_UNROLL_FOR_LIMIT"] = "3"
        try:
            counts, digest, result = elaborate(arguments.fsim, workspace, "work.tb")
            check(counts.get("replayed", 0) == 0 and counts.get("filled", 0) > 0,
                  f"vhdl: entries replayed under another setting: {counts}")
        finally:
            del os.environ["FSIM_VHDL_UNROLL_FOR_LIMIT"]
        counts = elaborate(arguments.fsim, workspace, "work.tb")[0]
        check(counts.get("replayed") == filled,
              f"vhdl: the default setting's entries were not kept: {counts}")
        # Another top calls the package from its own process, in a
        # VHDL-2019 design: the bodies tb filled are not replayed into it,
        # and its design is the one elaborated without the cache (audit F1).
        elaborate(arguments.fsim, workspace, "work.tb")
        shutil.copy(FIXTURES / "tb_wide.vhd", workspace / "tb_wide.vhd")
        run(arguments.fsim, workspace, "compile", "-q", "--standard", "2019",
            "tb_wide.vhd")
        counts, digest, result = elaborate(arguments.fsim, workspace, "work.tb_wide")
        check(counts.get("replayed", 0) == 0,
              f"vhdl: tb's bodies replayed into another top: {counts}")
        check(uncached(arguments.fsim, workspace, "work.tb_wide") == (digest, result),
              "vhdl: tb_wide differs from its elaboration without the cache")
        check(result == ["RESULT wide total=" + str(5 * 3 * 2) + " pair=" + str(2 + 2 + 5 + 1)],
              f"vhdl tb_wide: {result}")
        # The same caller, in a design with a VHDL-2019 unit (tb_wide as a
        # second top): INTEGER is 64 bits for the whole design, so what tb
        # filled alone is not replayed, and the design is the one
        # elaborated without the cache (audit F1a, X4).
        elaborate(arguments.fsim, workspace, "work.tb")
        counts, digest, result = elaborate(arguments.fsim, workspace, "work.tb", "work.tb_wide")
        check(uncached(arguments.fsim, workspace, "work.tb", "work.tb_wide") == (digest, result),
              f"vhdl: tb with tb_wide differs from its elaboration without the cache: {counts}")
        counts, digest_again, _ = elaborate(arguments.fsim, workspace, "work.tb", "work.tb_wide")
        check(counts.get("replayed", 0) > 0 and digest_again == digest,
              f"vhdl: tb with tb_wide did not replay its own entries: {counts}")
        # The calling process is renamed: nothing filled under its old name
        # is replayed (a body's debug scope names its first caller), and the
        # design is the one elaborated without the cache.
        elaborate(arguments.fsim, workspace, "work.tb")
        bench = workspace / "tb.vhd"
        text = bench.read_text()
        check("  process\n    variable total" in text, "vhdl tb fixture changed")
        bench.write_text(text.replace("  process\n    variable total",
                                      "  driver : process\n    variable total"))
        run(arguments.fsim, workspace, "compile", "-q", "--standard", "2008", "tb.vhd")
        counts, digest, result = elaborate(arguments.fsim, workspace, "work.tb")
        check(counts.get("replayed", 0) == 0,
              f"vhdl: bodies replayed under a renamed caller: {counts}")
        check(uncached(arguments.fsim, workspace, "work.tb") == (digest, result),
              "vhdl: tb with a renamed process differs from its elaboration "
              "without the cache")
        # A body naming a signal by hierarchy path is not kept (audit C2).
        for name in ("path_pkg.vhd", "tb_path.vhd"):
            shutil.copy(FIXTURES / name, workspace / name)
        run(arguments.fsim, workspace, "compile", "-q", "--standard", "2008",
            "path_pkg.vhd", "tb_path.vhd")
        counts, _, result = elaborate(arguments.fsim, workspace, "work.tb_path")
        check(counts.get("refused name resolved by hierarchy path", 0) > 0
              and counts.get("filled", 0) == 0,
              f"vhdl: a body naming a path was kept: {counts}")
        check(result == ["RESULT path=42"], f"vhdl tb_path: {result}")
    finally:
        shutil.rmtree(workspace, ignore_errors=True)

    workspace = Path(tempfile.mkdtemp(prefix="lowered-body-sv.", dir=parent))
    try:
        source = workspace / "calc_pkg.sv"
        shutil.copy(FIXTURES / "calc_pkg.sv", source)
        dependency = workspace / "dep_sv.sv"
        shutil.copy(FIXTURES / "dep_sv.sv", dependency)
        sv_options = ("compile", "-q", "--lang", "systemverilog",
                      "--standard", "2017")
        compile_sv = (*sv_options, "calc_pkg.sv")
        run(arguments.fsim, workspace, *sv_options, "dep_sv.sv", "calc_pkg.sv")
        result = fill_then_replay(arguments.fsim, workspace, "work.tb_sv")
        check(result == ["RESULT total=30"], f"sv: {result}")
        # The package's checksum covers the packages it was compiled
        # against, as the workspace records them (its value of M is folded
        # into its own bodies: no reference to dep_sv_pkg is left to follow;
        # REPLAN R8h).
        before = cache_checksums(workspace).get("calc_sv_pkg", b"")
        check(b"+" in before, f"sv: calc_sv_pkg checksum without its dependencies: {before!r}")
        # That package is edited (its users are compiled again with it).
        dependency.write_text(dependency.read_text().replace(
            "localparam int M = 1;", "localparam int M = 2;"))
        run(arguments.fsim, workspace, *sv_options, "dep_sv.sv", "calc_pkg.sv")
        counts, _, result = elaborate(arguments.fsim, workspace, "work.tb_sv")
        check(counts.get("replayed", 0) == 0
              and counts.get("missed unit changed", 0) > 0,
              f"sv: bodies using an edited package were replayed: {counts}")
        check(result == ["RESULT total=60"], f"sv after the dependency edit: {result}")
        after = cache_checksums(workspace).get("calc_sv_pkg", b"")
        check(after.split(b"+")[1] != before.split(b"+")[1],
              f"sv: calc_sv_pkg dependency digest unchanged: {before!r} {after!r}")
        # An edited unit's bodies are lowered again, never replayed.
        text = source.read_text()
        check("localparam int K = 3;" in text, "sv fixture changed")
        source.write_text(text.replace("localparam int K = 3;",
                                       "localparam int K = 5;"))
        run(arguments.fsim, workspace, *compile_sv)
        counts, _, result = elaborate(arguments.fsim, workspace, "work.tb_sv")
        check(counts.get("replayed", 0) == 0,
              f"sv: bodies of an edited unit were replayed: {counts}")
        check(result == ["RESULT total=100"], f"sv after edit: {result}")
        # A second top disables a block of its own named like the package
        # function's: the design's disable labels change, so what tb_sv
        # filled alone is not replayed, and the design is the one
        # elaborated without the cache (audit C3).
        shutil.copy(FIXTURES / "disabler.sv", workspace / "disabler.sv")
        run(arguments.fsim, workspace, *sv_options, "disabler.sv")
        elaborate(arguments.fsim, workspace, "work.tb_sv")
        counts, digest, result = elaborate(arguments.fsim, workspace, "work.tb_sv",
                                           "work.disabler")
        check(uncached(arguments.fsim, workspace, "work.tb_sv", "work.disabler")
              == (digest, result),
              f"sv: tb_sv with disabler differs from its elaboration without the cache: {counts}")
        check(result == ["RESULT total=100"], f"sv with disabler: {result}")
        # A caller recompiled with another timescale alone: the package
        # function's time format takes the caller's time unit, so what it
        # filled is not replayed (audit C1).
        caller = workspace / "tb_time.sv"
        shutil.copy(FIXTURES / "tb_time.sv", caller)
        run(arguments.fsim, workspace, *sv_options, "tb_time.sv")
        elaborate(arguments.fsim, workspace, "work.tb_time")
        counts = elaborate(arguments.fsim, workspace, "work.tb_time")[0]
        check(counts.get("replayed", 0) > 0, f"sv tb_time did not replay: {counts}")
        caller.write_text(caller.read_text().replace("`timescale 1ns/1ps", "`timescale 1ps/1ps"))
        run(arguments.fsim, workspace, *sv_options, "tb_time.sv")
        counts, digest, result = elaborate(arguments.fsim, workspace, "work.tb_time")
        check(uncached(arguments.fsim, workspace, "work.tb_time") == (digest, result),
              f"sv: tb_time after a timescale change differs from its elaboration "
              f"without the cache: {counts} {result}")
    finally:
        shutil.rmtree(workspace, ignore_errors=True)
    print("lowered-body cache: fill, replay and edit checks passed")


if __name__ == "__main__":
    main()
