# SPDX-License-Identifier: Apache-2.0
"""Checks of the derived per-standard IEEE and STD package sources (the
ieee/ and std/ directories of each derived tree).

  sources  ROOT TABLE REWRITES DERIVED
                                  byte reproduction, that every change is
                                  inside a declared removal or rewrite row,
                                  the checksums, no names of later standards
                                  in the 87/93/02 texts, and that the checker
                                  catches added, changed and unlisted-removed
                                  lines
  analysis FSIM FINDINGS DERIVED WORK
                                  every derived file is analyzed by fsim under
                                  its own standard; the pinned findings are the
                                  only failures
Both of the first two modes also check the neighbours of the 2019 tree and of
DERIVED in third_party: synopsys-ieee (vendored Synopsys packages), its
declaration-only derived trees synopsys-derived (the rows of
scripts/vhdl_synopsys_removals.tsv next to TABLE) and src/vhdl/vital (fsim's
clean-room VITAL declarations, declaration only); each against its SHA256SUMS.

  names    TOOL_OUTPUT DERIVED DIFFERENCES REVISIONS
                                  the names each derived package declares are
                                  the names fsim's projection gives that
                                  standard, except the pinned differences
"""

import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import derive_ieee_packages as derive  # noqa: E402


def read(path):
    return Path(path).read_bytes().decode("latin-1")


# Predefined names and types that first appear in IEEE Std 1076-2008 (5.2.6,
# 5.3.2.2, 5.7): a derived file of an older standard must not use them. The
# analysis of fsim does not resolve names inside subprogram bodies, so this
# token check is the strict test of the derived texts for these names.
LATER_NAMES = ("maximum", "minimum", "to_string", "to_hstring", "to_ostring",
               "boolean_vector", "integer_vector", "time_vector")


def later_name_problems(text):
    found = set()
    for kind, word, _, _ in derive.lex(text):
        if kind == "w":
            low = word.lower()
            if low in LATER_NAMES or low.startswith("unresolved_"):
                found.add(low)
    return sorted(found)


def check_sources(root, table_path, rewrites_path, derived):
    table = derive.load_table(table_path)
    rewrites = derive.load_rewrites(rewrites_path)
    problems = []
    used_rows = set()
    for standard in derive.STANDARDS:
        entries, unmatched, extra = derive.tree_files(root, table, rewrites,
                                                      standard)
        files = {tree_name: data for tree_name, _, _, data in entries}
        origin = {tree_name: (name, deriving)
                  for tree_name, name, deriving, _ in entries}
        for row in unmatched:
            problems.append("table line %d matches nothing (%s %s)" %
                            (row.line, row.standard, row.package))
        for package in sorted(extra):
            problems.append("rows for %s package %s, which that standard "
                            "does not have" % (standard, package))
        tree = Path(derived) / standard
        present = sorted("%s/%s" % (library, p.name)
                         for library in ("ieee", "std")
                         for p in (tree / library).glob("*.vhdl"))
        if present != sorted(files):
            problems.append("%s: files %s differ from the generator's %s" %
                            (standard, present, sorted(files)))
        for name, data in files.items():
            on_disk = (tree / name).read_bytes() if (tree / name).exists() \
                else None
            if on_disk != data:
                problems.append("%s/%s is not the generator output" %
                                (standard, name))
                continue
            original, deriving = origin[name]
            package = derive.unit_name(original)
            for problem in derive.check_traceability(
                    root, table, rewrites, deriving, package, original, data):
                problems.append("%s/%s: %s" % (standard, name, problem))
            if standard != "2008":
                later = later_name_problems(derive.split_header(data)[1])
                if later:
                    problems.append("%s/%s uses names of later standards: %s" %
                                    (standard, name, later))
        sums = Path(derived) / standard / "SHA256SUMS"
        if sums.read_bytes() != derive.sums_for(files).encode():
            problems.append("%s/SHA256SUMS is stale" % standard)
        readme = Path(derived) / standard / "README.md"
        if readme.read_bytes() != derive.readme_for(standard, files).encode():
            problems.append("%s/README.md is stale" % standard)
    # The checker must catch each kind of tampering.
    files, _, _ = derive.derive(root, table, rewrites, "1993")
    name = "ieee/std_logic_1164.vhdl"
    original = files[name]
    header, body = derive.split_header(original)
    lines = body.split("\n")
    tampered = {
        "an added line": "\n".join(lines[:10] + ["  -- added"] + lines[10:]),
        "a changed line": "\n".join(
            lines[:10] + [lines[10] + " "] + lines[11:]),
        "an unlisted removal": "\n".join(lines[:10] + lines[11:]),
    }
    for what, text in tampered.items():
        found = derive.check_traceability(
            root, table, rewrites, "1993", "std_logic_1164", name,
            (header + text).encode("latin-1"))
        if not found:
            problems.append("the traceability check missed " + what)
    if derive.check_traceability(root, table, rewrites, "1993",
                                 "std_logic_1164", name, original):
        problems.append("the traceability check rejects the generator output")
    # The same for a file of library STD (a removal row of std/textio.vhdl).
    files, _, _ = derive.derive(root, table, rewrites, "1993")
    name = "std/textio.vhdl"
    original = files[name]
    header, body = derive.split_header(original)
    lines = body.split("\n")
    start = [i for i, line in enumerate(lines)
             if line.startswith("  procedure WRITELINE")][0] - 2
    if not derive.check_traceability(
            root, table, rewrites, "1993", "textio", name,
            (header + "\n".join(lines[:start + 2] + lines[start + 3:])
             ).encode("latin-1")):
        problems.append("the traceability check missed an unlisted removal "
                        "in std/textio.vhdl")
    if derive.check_traceability(root, table, rewrites, "1993", "textio",
                                 name, original):
        problems.append("the traceability check rejects std/textio.vhdl")
    if later_name_problems("x := MAXIMUM(1, 2);") != ["maximum"]:
        problems.append("the later-standard name check does not work")
    problems += check_synopsys_sources(root, table_path, derived)
    problems += check_vital_sources(root)
    return problems


# ----------------------------------------------- Synopsys and VITAL trees

COPYRIGHT_LINES = ("provided that this copyright statement is not removed",
                   "any derivative work contains this copyright notice")
# Analysis of a declaration-only file as user code: a package subprogram has no
# body (FSIM-FE-VHDECL-004) and a deferred constant has no full declaration
# (FSIM-FE-VHDECL-001); the precompiled library binds them natively.
DECLARATION_ONLY_CODES = ("FSIM-FE-VHDECL-001", "FSIM-FE-VHDECL-004")
# fsim's clean-room VITAL declarations (src/vhdl/vital; owner 11-21: VITAL 95
# in the VHDL-1987 library, VITAL 2000 in every other one). They have no
# bodies: fsim implements the subprograms natively.
VITAL_FILES = {
    "1995": ("vital_timing", "vital_primitives"),
    "2000": ("vital_timing", "vital_primitives", "vital_memory"),
}
VITAL_EDITIONS = {
    "1995": ("1987",),
    "2000": ("1993", "2000", "2002", "2008", "2019"),
}


def read_sums(directory):
    """{file name: hash} of a SHA256SUMS file."""
    result = {}
    for line in (Path(directory) / "SHA256SUMS").read_text().split("\n"):
        if line:
            digest, name = line.split("  ", 1)
            result[name] = digest
    return result


def vendored_problems(directory, label, suffix=".vhdl"):
    """The files of a vendored directory are exactly the files of its
    SHA256SUMS and match their checksums."""
    problems = []
    directory = Path(directory)
    sums = read_sums(directory)
    # SHA256SUMS names use '/', whatever the host's path separator.
    present = sorted(p.relative_to(directory).as_posix()
                     for p in directory.rglob("*" + suffix))
    if present != sorted(sums):
        problems.append("%s: files %s differ from SHA256SUMS %s" %
                        (label, present, sorted(sums)))
    for name, digest in sums.items():
        if not (directory / name).exists():
            continue
        if derive.sha256_hex((directory / name).read_bytes()) != digest:
            problems.append("%s/%s does not match its checksum" % (label,
                                                                    name))
    return problems


def synopsys_body_text(syn_root, package, tree):
    """The vendored package body of a Synopsys package as it applies to a
    tree: the Synopsys text marks the declarations and bodies that VHDL-2008
    must not see with `--!V08` and `--START-!V08`/`--END-!V08`."""
    path = Path(syn_root) / (package + ".vhdl")
    text = path.read_bytes().decode("latin-1")
    if package == "std_logic_misc":
        body = (Path(syn_root) / "std_logic_misc-body.vhdl").read_bytes(
            ).decode("latin-1")
    else:
        body = text[len(derive.synopsys_declaration(text)):]
    if tree != "2008":
        return body
    lines = []
    skip = False
    for line in body.split("\n"):
        if "START-!V08" in line:
            skip = True
        elif "END-!V08" in line:
            skip = False
        elif not skip and not line.rstrip().endswith("--!V08"):
            lines.append(line)
    return "\n".join(lines)


def check_synopsys_sources(root, table_path, derived):
    third_party = Path(root).parent
    syn_root = third_party / "synopsys-ieee"
    syn_derived = Path(derived).parent / "synopsys-derived"
    table = derive.load_table(Path(table_path).parent /
                              "vhdl_synopsys_removals.tsv")
    problems = vendored_problems(syn_root, "synopsys-ieee")
    for tree in derive.SYNOPSYS_TREES:
        files, unmatched, extra = derive.derive_synopsys(syn_root, table, tree)
        for row in unmatched:
            problems.append("synopsys table line %d matches nothing (%s %s)" %
                            (row.line, row.standard, row.package))
        for package in sorted(extra):
            problems.append("synopsys rows for %s package %s, which that "
                            "tree does not have" % (tree, package))
        base = syn_derived / tree
        present = sorted("ieee/" + p.name
                         for p in (base / "ieee").glob("*.vhdl"))
        if present != sorted(files):
            problems.append("synopsys %s: files %s differ from the "
                            "generator's %s" % (tree, present, sorted(files)))
        for name, data in files.items():
            target = base / name
            if not target.exists() or target.read_bytes() != data:
                problems.append("synopsys-derived/%s/%s is not the generator "
                                "output" % (tree, name))
                continue
            package = derive.unit_name(name)
            original = (syn_root / (package + ".vhdl")).read_bytes().decode(
                "latin-1")
            declaration = derive.synopsys_declaration(original)
            for problem in derive.check_traceability(
                    None, table, [], tree, package, name, data,
                    original_text=declaration, header_rows=False):
                problems.append("synopsys-derived/%s/%s: %s" % (tree, name,
                                                                problem))
            header, body = derive.split_header(data)
            for needle in COPYRIGHT_LINES + ("Synopsys, Inc.",):
                if needle not in body[:1200]:
                    problems.append("synopsys-derived/%s/%s lost its "
                                    "copyright statement" % (tree, name))
            if re.search(r"(?im)^\s*package\s+body\b", body):
                problems.append("synopsys-derived/%s/%s has a package body" %
                                (tree, name))
        if (base / "SHA256SUMS").read_bytes() != \
                derive.sums_for(files).encode():
            problems.append("synopsys-derived/%s/SHA256SUMS is stale" % tree)
        if (base / "README.md").read_bytes() != \
                derive.synopsys_readme_for(tree, files).encode():
            problems.append("synopsys-derived/%s/README.md is stale" % tree)
    # The checker must catch each kind of tampering.
    files, _, _ = derive.derive_synopsys(syn_root, table, "1987")
    name = "ieee/std_logic_unsigned.vhdl"
    original = (syn_root / "std_logic_unsigned.vhdl").read_bytes().decode(
        "latin-1")
    declaration = derive.synopsys_declaration(original)
    header, body = derive.split_header(files[name])
    lines = body.split("\n")
    tampered = {
        "an added line": "\n".join(lines[:40] + ["  -- added"] + lines[40:]),
        "a changed line": "\n".join(lines[:40] + [lines[40] + " "] +
                                    lines[41:]),
        "an unlisted removal": "\n".join(lines[:40] + lines[41:]),
    }
    for what, text in tampered.items():
        if not derive.check_traceability(
                None, table, [], "1987", "std_logic_unsigned", name,
                (header + text).encode("latin-1"),
                original_text=declaration, header_rows=False):
            problems.append("the synopsys traceability check missed " + what)
    if derive.check_traceability(
            None, table, [], "1987", "std_logic_unsigned", name, files[name],
            original_text=declaration, header_rows=False):
        problems.append("the synopsys traceability check rejects the "
                        "generator output")
    if not declaration.rstrip().endswith("end STD_LOGIC_UNSIGNED;"):
        problems.append("synopsys_declaration does not end at the package "
                        "declaration")
    return problems


def vital_root(root):
    """src/vhdl/vital of the checkout whose third_party/ieee-1076-2019 is
    ROOT."""
    return Path(root).resolve().parent.parent / "src" / "vhdl" / "vital"


def check_vital_sources(root):
    vital = vital_root(root)
    problems = vendored_problems(vital, "src/vhdl/vital")
    expected = sorted(
        "%s/%s.vhdl" % (directory, name)
        for directory in VITAL_FILES for name in VITAL_FILES[directory])
    if sorted(read_sums(vital)) != expected:
        problems.append("src/vhdl/vital/SHA256SUMS does not list exactly %s" %
                        expected)
    return problems


def scratch_check(fsim, standard, files, workdir):
    """(returncode, output, codes) of `fsim check` of files."""
    Path(workdir).mkdir(parents=True, exist_ok=True)
    result = subprocess.run(
        [fsim, "check", "--standard", standard] + [str(f) for f in files],
        capture_output=True, text=True, cwd=workdir, timeout=900)
    output = result.stdout + result.stderr
    return result.returncode, output, FINDING.findall(output)


def rename_ieee(text):
    """The text with the units of library ieee named in library work (the
    scratch analysis compiles the package files as user code)."""
    return re.sub(
        r"(?i)\bieee\.(std_logic_(?:arith|unsigned|signed|misc|textio)|"
        r"vital_(?:timing|primitives|memory))",
        lambda m: "work." + m.group(1), text)


def analysis_group(fsim, label, standard, declarations, bodies, work):
    """Problems of one group of package files under one standard: the
    declaration files alone only fail with DECLARATION_ONLY_CODES, and the
    declaration files with the vendored bodies analyze cleanly."""
    problems = []
    scratch = Path(work) / label / standard
    scratch.mkdir(parents=True, exist_ok=True)
    files = {}
    for kind, entries in (("decl", declarations), ("body", bodies)):
        for name, text in entries:
            path = scratch / (kind + "-" + name + ".vhdl")
            path.write_bytes(rename_ieee(text).encode("latin-1"))
            files[(kind, name)] = path
    decl_files = [files[("decl", n)] for n, _ in declarations]
    full = decl_files + [files[("body", n)] for n, _ in bodies]
    code, output, codes = scratch_check(fsim, standard, decl_files, scratch)
    unexpected = sorted(set(codes) - set(DECLARATION_ONLY_CODES))
    if unexpected:
        problems.append("%s %s (declarations only): unexpected %s: %s" % (
            label, standard, unexpected,
            [line for line in output.split("\n") if "error[" in line][:2]))
    if code != 0 and not codes:
        problems.append("%s %s (declarations only) fails without a finding" %
                        (label, standard))
    if not bodies:
        return problems
    code, output, codes = scratch_check(fsim, standard, full, scratch)
    if code != 0:
        problems.append("%s %s (declarations and bodies) fails: %s" % (
            label, standard, [line for line in output.split("\n")
                              if "error[" in line][:2]))
    return problems


def check_synopsys_vital_analysis(fsim, derived, work):
    problems = []
    third_party = Path(derived).parent
    syn_root = third_party / "synopsys-ieee"
    for tree in derive.SYNOPSYS_TREES:
        order = [p for p in derive.SYNOPSYS_ORDER
                 if p in derive.SYNOPSYS_PACKAGES[tree]]
        declarations = [
            (p, read(third_party / "synopsys-derived" / tree / "ieee" /
                     (p + ".vhdl"))) for p in order]
        bodies = [(p, synopsys_body_text(syn_root, p, tree)) for p in order]
        for standard in derive.SYNOPSYS_SERVES[tree]:
            problems += analysis_group(fsim, "synopsys-" + tree, standard,
                                       declarations, bodies, work)
    vital = third_party.resolve().parent / "src" / "vhdl" / "vital"
    for directory in VITAL_FILES:
        declarations = [(n, read(vital / directory / (n + ".vhdl")))
                        for n in VITAL_FILES[directory]]
        bodies = []
        for standard in VITAL_EDITIONS[directory]:
            problems += analysis_group(fsim, "vital-" + directory, standard,
                                       declarations, bodies, work)
    return problems


FINDING = re.compile(r"error\[([A-Z0-9-]+)\]")
DEPENDENCIES = {"math_complex": ["math_real"]}


def check_analysis(fsim, findings_path, derived, work):
    expected = {}
    for line in Path(findings_path).read_text().split("\n"):
        if line and not line.startswith("#"):
            standard, package, code, note = line.split("\t")
            expected[(standard, package)] = code
    problems = []
    seen = set()
    for standard, library in [(s, lib) for s in derive.STANDARDS
                              for lib in ("ieee", "std")]:
        tree = Path(derived) / standard / library
        packages = sorted({p.name.replace("-body", "")[:-len(".vhdl")]
                           for p in tree.glob("*.vhdl")})
        for package in packages:
            files = []
            for name in DEPENDENCIES.get(package, []) + [package]:
                files.append(tree / (name + ".vhdl"))
                if (tree / (name + "-body.vhdl")).exists():
                    files.append(tree / (name + "-body.vhdl"))
            workdir = Path(work)
            workdir.mkdir(parents=True, exist_ok=True)
            # An overlay's file (textio-2000) is a file of its own standard.
            checked = next((o for o in derive.OVERLAYS
                            if package.endswith("-" + o)), standard)
            result = subprocess.run(
                [fsim, "check", "--standard", checked] + [str(f) for f in files],
                capture_output=True, text=True, cwd=workdir, timeout=600)
            output = result.stdout + result.stderr
            codes = FINDING.findall(output)
            key = (standard, package)
            if result.returncode == 0:
                if key in expected:
                    problems.append("%s %s now analyzes; drop its finding" %
                                    key)
            else:
                seen.add(key)
                if key not in expected:
                    problems.append("%s %s fails analysis: %s" % (
                        key + (output.strip().split("\n")[0],)))
                elif not codes or codes[0] != expected[key]:
                    problems.append("%s %s fails with %s, pinned %s" % (
                        key + (codes[:1], expected[key])))
    for key in expected:
        if key not in seen and key not in [
                (s, p) for s in derive.STANDARDS
                for p in derive.packages_of(s)]:
            problems.append("pinned finding for unknown file %s" % (key,))
    problems += check_synopsys_vital_analysis(fsim, derived, work)
    return problems


def normalize_name(name):
    return name.strip('"').lower()


LEVELS = {"1987": 0, "1993": 1, "2002": 1, "2008": 2, "2019": 3}
REVISION_LEVELS = {"1987": 0, "1993": 1, "2008": 2, "2019": 3}


def overload_of_key(key):
    match = re.match(r'(?:function|procedure)\|("[^"]+"|[^(]+)\((.*?)\)(?:->.*)?$',
                     key)
    if not match:
        return None
    name = match.group(1).strip('"')
    types = match.group(2).replace("unresolved_", "")
    return "%s(%s)" % (name, types.replace(" ", ""))


def revision_differences(derived, revisions_path):
    """Per standard and package, the subprogram overloads that the derived
    declaration file has and the first-revision table
    (scripts/vhdl_intrinsic_revisions.tsv) does not allow, and the reverse."""
    table = {}
    for line in Path(revisions_path).read_text().split("\n"):
        if line and not line.startswith("#"):
            package, name, types, revision = line.split("\t")
            table.setdefault(package, []).append(
                ("%s(%s)" % (name, types.replace(" ", "")),
                 REVISION_LEVELS[revision]))
    result = {}
    for standard in ("1987", "1993", "2002", "2008"):
        for package, entries in table.items():
            path = Path(derived) / standard / "ieee" / (package + ".vhdl")
            if not path.exists():
                continue
            ours = set()
            for item in derive.split_items(read(path)):
                overload = overload_of_key(item.key)
                if overload is not None:
                    ours.add(overload.replace("std_ulogic", "std_logic"))
            theirs = {name.replace("std_ulogic", "std_logic")
                      for name, level in entries if level <= LEVELS[standard]}
            if ours - theirs:
                result[(standard, package, "derived-only-vs-revisions")] = \
                    ours - theirs
            if theirs - ours:
                result[(standard, package, "revisions-only")] = theirs - ours
    return result


def generic_clause_names(text):
    """The names a generic package's generic clause declares (IEEE 1076-2019
    6.5.6.2): constants and types; an instance declares them (4.9)."""
    text = re.sub(r"--[^\n]*", "", text)
    match = re.search(r"(?is)\bpackage\s+\w+\s+is\s+generic\s*\(", text)
    if match is None:
        return set()
    depth, begin, end = 1, match.end(), match.end()
    while end < len(text) and depth:
        depth += {"(": 1, ")": -1}.get(text[end], 0)
        end += 1
    names = set()
    for item in text[begin:end - 1].split(";"):
        item = item.strip()
        if re.match(r"(?is)package\s", item):
            # An interface package denotes the actual package in the instance
            # (IEEE 1076-2019 6.5.5, 4.9): it declares nothing there.
            continue
        type_name = re.fullmatch(r"(?is)type\s+(\w+)", item)
        constants = re.match(r"(?is)(?:constant\s+)?(\w+(?:\s*,\s*\w+)*)\s*:",
                             item)
        if type_name:
            names.add(type_name.group(1).lower())
        elif constants:
            names |= {n.strip().lower() for n in constants.group(1).split(",")}
        elif item:
            raise ValueError("unhandled generic: " + item[:40])
    return names


def name_differences(tool_output, derived, revisions_path):
    """({(standard, package, side): names}, problems)."""
    fsim_names = {}
    for line in Path(tool_output).read_text().split("\n"):
        if not line:
            continue
        fields = line.split("\t")
        if fields[0] == "UNAVAILABLE":
            fsim_names.setdefault((fields[1], fields[2]), None)
        else:
            current = fsim_names.get((fields[1], fields[2])) or set()
            fsim_names[(fields[1], fields[2])] = current | set(fields[3:])
    packages = ["std_logic_1164", "std_logic_textio", "numeric_bit",
                "numeric_std", "math_real", "math_complex",
                "numeric_bit_unsigned", "numeric_std_unsigned",
                "fixed_float_types", "fixed_generic_pkg", "fixed_pkg",
                "float_generic_pkg", "float_pkg"]
    problems = []
    found = {}
    for standard in ("1987", "1993", "2002", "2008", "2019"):
        for package in packages:
            if standard == "2019":
                path = Path(derived).parent / "ieee-1076-2019" / "ieee" / (
                    package + ".vhdl")
            elif package == "std_logic_textio" and standard < "2008":
                # Before IEEE Std 1076-2008 16.7 the name is the Synopsys
                # package's, compiled from synopsys-derived/1987 (gate BD2
                # E2).
                path = Path(derived).parent / "synopsys-derived" / "1987" / \
                    "ieee" / (package + ".vhdl")
            else:
                path = Path(derived) / standard / "ieee" / (package + ".vhdl")
            theirs = fsim_names.get((standard, package), "missing")
            if theirs == "missing":
                problems.append("the tool printed nothing for %s %s" %
                                (standard, package))
                continue
            has_file = path.exists()
            if not has_file and theirs is None:
                continue
            ours = {normalize_name(n) for n in derive.declared_names(
                read(path))} if has_file else set()
            ours.discard("")
            if theirs is None:
                found[(standard, package, "derived-only")] = ours
                continue
            if package in ("fixed_pkg", "float_pkg"):
                # Instantiations of the generic packages: the declarations
                # are those of the generic package (IEEE 1076-2019 4.7).
                generic = path.with_name(package.replace("_pkg", "_generic_pkg")
                                         + ".vhdl")
                generic_text = read(generic)
                ours = {normalize_name(n) for n in derive.declared_names(
                    generic_text)}
                # The instance declares the generics as constants and
                # subtypes of its own (IEEE 1076-2019 4.9), which the generic
                # package declares in its generic clause only.
                ours |= generic_clause_names(generic_text)
                ours.discard("")
            only_ours = ours - theirs
            only_theirs = theirs - ours
            if only_ours:
                found[(standard, package, "derived-only")] = only_ours
            if only_theirs:
                found[(standard, package, "fsim-only")] = only_theirs
    found.update(revision_differences(derived, revisions_path))
    return found, problems


def check_names(tool_output, derived, differences_path, revisions_path):
    found, problems = name_differences(tool_output, derived, revisions_path)
    pinned = {}
    for line in Path(differences_path).read_text().split("\n"):
        if line and not line.startswith("#"):
            standard, package, side, names, klass, note = line.split("\t")
            if klass not in ("fsim projection bug", "derivation limitation") \
                    or not note.strip():
                problems.append("bad class or empty finding: %s" % line[:60])
            pinned[(standard, package, side)] = set(names.split(";;"))
    for key, names in found.items():
        if pinned.get(key) != names:
            problems.append("%s: differences %s, pinned %s" % (
                key, sorted(names)[:8], sorted(pinned.get(key, []))[:8]))
    for key in pinned:
        if key not in found:
            problems.append("pinned difference %s no longer exists" % (key,))
    return problems


def main():
    mode = sys.argv[1]
    if mode == "sources":
        problems = check_sources(*sys.argv[2:6])
    elif mode == "analysis":
        problems = check_analysis(*sys.argv[2:6])
    elif mode == "names":
        problems = check_names(*sys.argv[2:6])
    else:
        problems = ["unknown mode " + mode]
    for problem in problems:
        print("FAIL:", problem)
    if not problems:
        print("ieee derived %s check: ok" % mode)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
