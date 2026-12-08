# SPDX-License-Identifier: Apache-2.0
"""Every C++ function an installed fsim header declares out of line is
exported by an installed library.

The shipped libraries export only what fsim's own binaries call, so a C++
declaration in an installed header whose definition is hidden can be
compiled against but never linked. The check reads the declarations from
clang's AST of one translation unit that includes every installed fsim
header, and the exports from each installed shared library's dynamic symbol
table (ELF). C entry points are checked by their own versioned-export
contracts; some (fsim_plugin_init_v1) are defined by plug-ins, not by fsim.

usage: check_installed_header_exports.py CLANG NM INCLUDE_DIR WORK_DIR LIB_DIR...
"""

import json
import os
import subprocess
import sys

FUNCTION_KINDS = {
    "FunctionDecl",
    "CXXMethodDecl",
    "CXXConstructorDecl",
    "CXXDestructorDecl",
    "CXXConversionDecl",
}
TEMPLATE_KINDS = {
    "FunctionTemplateDecl",
    "ClassTemplateDecl",
    "ClassTemplatePartialSpecializationDecl",
}


def installed_headers(include_dir):
    headers = []
    root = os.path.join(include_dir, "fsim")
    for directory, _, files in os.walk(root):
        for name in files:
            if name.endswith((".h", ".hpp")):
                path = os.path.join(directory, name)
                headers.append(os.path.relpath(path, include_dir).replace(os.sep, "/"))
    return sorted(headers)


def declared_functions(clang, include_dir, work_dir, headers):
    source = os.path.join(work_dir, "installed_header_exports.cpp")
    with open(source, "w", encoding="utf-8") as stream:
        for header in headers:
            stream.write(f"#include <{header}>\n")
    result = subprocess.run(
        [clang, "-std=c++20", "-fsyntax-only", "-I" + include_dir,
         "-Xclang", "-ast-dump=json", source],
        capture_output=True, text=True, check=False)
    if result.returncode != 0:
        sys.exit(f"installed headers do not compile together:\n{result.stderr}")
    fsim_root = os.path.realpath(os.path.join(include_dir, "fsim")) + os.sep
    found = {}
    # Iterative walk: the dump of the standard library is deep.
    stack = [(json.loads(result.stdout), None, False)]
    while stack:
        node, current, in_template = stack.pop()
        location = node.get("loc", {})
        current = (location.get("file")
                   or location.get("expansionLoc", {}).get("file")
                   or location.get("spellingLoc", {}).get("file")
                   or current)
        kind = node.get("kind")
        if kind in TEMPLATE_KINDS:
            in_template = True
        if (kind in FUNCTION_KINDS and not in_template and current
                and os.path.realpath(current).startswith(fsim_root)
                and not node.get("inline") and not node.get("isImplicit")
                and not node.get("explicitlyDeleted")
                and not node.get("explicitlyDefaulted") and not node.get("pure")
                and node.get("mangledName", "").startswith("_Z")
                and not any(child.get("kind") == "CompoundStmt"
                            for child in node.get("inner", []))):
            found[node["mangledName"]] = (
                os.path.relpath(os.path.realpath(current), os.path.dirname(fsim_root[:-1])))
        for child in node.get("inner", []) or []:
            stack.append((child, current, in_template))
    return found


def exported_symbols(nm, library_dirs):
    exported = set()
    for directory in library_dirs:
        for name in sorted(os.listdir(directory)):
            path = os.path.join(directory, name)
            if ".so" not in name or os.path.islink(path) or not os.path.isfile(path):
                continue
            result = subprocess.run([nm, "-D", "--defined-only", path],
                                    capture_output=True, text=True, check=False)
            for line in result.stdout.splitlines():
                fields = line.split()
                if len(fields) >= 3:
                    exported.add(fields[2].split("@")[0])
    return exported


def main():
    if len(sys.argv) < 6:
        sys.exit(__doc__)
    clang, nm, include_dir, work_dir = sys.argv[1:5]
    library_dirs = sys.argv[5:]
    os.makedirs(work_dir, exist_ok=True)
    headers = installed_headers(include_dir)
    declared = declared_functions(clang, include_dir, work_dir, headers)
    exported = exported_symbols(nm, library_dirs)
    if not exported:
        sys.exit("no installed shared library exports anything")
    hidden = sorted((header, symbol) for symbol, header in declared.items()
                    if symbol not in exported)
    if hidden:
        lines = "\n".join(f"  {header}: {symbol}" for header, symbol in hidden)
        sys.exit(f"{len(hidden)} C++ functions installed headers declare are "
                 f"not exported by an installed library:\n{lines}")
    print(f"{len(headers)} installed headers, {len(declared)} out-of-line C++ "
          f"functions, all exported")


if __name__ == "__main__":
    main()
