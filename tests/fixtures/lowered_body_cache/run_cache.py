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
import sqlite3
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


def design_digest(workspace):
    design = workspace / ".fsim" / "snapshots" / "default.fsimdesign"
    connection = sqlite3.connect(f"file:{design}?mode=ro", uri=True)
    digest = hashlib.sha256()
    try:
        tables = connection.execute(
            "select name from sqlite_master where type='table' "
            "order by name").fetchall()
        for (table,) in tables:
            rows = connection.execute(f'select * from "{table}"').fetchall()
            for row in sorted(rows, key=repr):
                digest.update(repr((table,) + tuple(
                    hashlib.sha256(value).hexdigest()
                    if isinstance(value, bytes) else value
                    for value in row)).encode())
    finally:
        connection.close()
    return digest.hexdigest()


def cache_checksums(workspace):
    """The checksums the cache file records, by unit name."""
    data = (workspace / ".fsim" / "cache" / "lowered-bodies.fsimcache").read_bytes()
    at = len(b"fsim lowered bodies v1\n")

    def text(bytes_, at):
        (size,) = struct.unpack_from("<Q", bytes_, at)
        return bytes_[at + 8:at + 8 + size], at + 8 + size

    _, at = text(data, at)
    result = {}
    while at < len(data):
        _, at = text(data, at)
        payload, at = text(data, at)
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
    units and their checksums (application_lowered_body_store.cpp)."""
    data = (workspace / ".fsim" / "cache" / "lowered-bodies.fsimcache").read_bytes()
    magic = b"fsim lowered bodies v1\n"
    check(data.startswith(magic), "cache file magic")
    at = len(magic)

    def text(bytes_, at):
        (size,) = struct.unpack_from("<Q", bytes_, at)
        return bytes_[at + 8:at + 8 + size], at + 8 + size

    _, at = text(data, at)
    entries = []
    while at < len(data):
        _, at = text(data, at)
        payload, at = text(data, at)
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
    magic = b"fsim lowered bodies v1\n"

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
        output += put(key) + put(payload[:8] + units + payload[inner:])
    check(changed > 0, f"no cache entry depends on {name}")
    path.write_bytes(output)


def elaborate(fsim, workspace, top):
    output = run(fsim, workspace, "elaborate", "-q", top, profile=True)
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
    finally:
        shutil.rmtree(workspace, ignore_errors=True)
    print("lowered-body cache: fill, replay and edit checks passed")


if __name__ == "__main__":
    main()
