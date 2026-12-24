#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generated designs: `[name]` as an array size or an associative index type.

Each design declares a few short names again and again, as constants
(parameters, enumeration literals, genvars) or as types, in a package, a
module, classes, functions, blocks and generate blocks. The generator keeps
its own table of what each scope declares (IEEE 1800-2023 23.9, 26.3), so it
knows whether each `int v[name]` is an array of that size (7.4.2) or an
associative array (7.8), and the design prints which one it is.
"""
import argparse
import concurrent.futures
import pathlib
import random
import subprocess
import sys
import tempfile

NAMES = ("A", "B", "K", "N")


class Design:
    def __init__(self, seed):
        self.random = random.Random(seed)
        self.count = 0
        self.expected = []

    def declare(self, scope, taken, where):
        """One declaration of a free name; scope maps names to int or 'type'."""
        free = [name for name in NAMES if name not in taken]
        if not free:
            return ""
        name = self.random.choice(free)
        taken.add(name)
        if self.random.random() < 0.5:
            scope[name] = "type"
            if where == "class" or self.random.random() < 0.7:
                return f"typedef {self.random.choice(('byte', 'int', 'bit [3:0]'))} {name};"
            return f"typedef enum {{ L{self.fresh()}, L{self.fresh()} }} {name};"
        size = self.random.randint(2, 6)
        scope[name] = size
        if where in ("package", "module") and self.random.random() < 0.3:
            return f"typedef enum {{ {name} = {size} }} e{self.fresh()};"
        kind = self.random.choice(("localparam int", "localparam"))
        return f"{kind} {name} = {size};"

    def fresh(self):
        self.count += 1
        return self.count

    def dimension(self, scope):
        """A dimension and what it is: ('size', n) or ('key', None)."""
        visible = [name for name in NAMES if name in scope]
        choice = self.random.random()
        if not visible or choice < 0.1:
            size = self.random.randint(2, 5)
            return f"[{size}]", size
        name = self.random.choice(visible)
        what = scope[name]
        if what == "type":
            return f"[{name}]", None
        if choice < 0.25:
            return f"[{name}+1]", what + 1
        return f"[{name}]", what

    def variable(self, scope):
        """A declaration, the statements that fill it, and its report."""
        name = f"v{self.fresh()}"
        first, size = self.dimension(scope)
        if size is not None and self.random.random() < 0.3:
            second, inner = self.dimension(scope)
        else:
            second, inner = "", 0
        declaration = f"int {name}{first}{second};"
        if size is None:
            return declaration, f"{name}[{first[1:-1]}'(1)] = 1;", f"{name}.num()", 1
        if inner is None:
            return (declaration, f"{name}[1][{second[1:-1]}'(1)] = 1;",
                    f"$size({name})*10 + {name}[1].num()", size * 10 + 1)
        if second:
            return declaration, "", f"$size({name})*10 + $size({name}, 2)", size * 10 + inner
        return declaration, "", f"$size({name})", size

    def show(self, report, value):
        label = self.fresh()
        self.expected.append(f"r{label} {value}")
        return f'$display("r{label} %0d", {report});'

    def body(self, scope, where, count=2):
        """Declarations and uses of a scope, with its statements."""
        taken = set()
        inner = dict(scope)
        declarations, statements = [], []
        for _ in range(count):
            declarations.append(self.declare(inner, taken, where))
            text, fill, report, value = self.variable(inner)
            # A name used from an outer scope is not declared again here.
            taken.update(name for name in NAMES if f"[{name}" in text)
            declarations.append(text)
            statements += [fill, self.show(report, value)]
        return inner, declarations, statements

    def text(self):
        rng = self.random
        package = {}
        taken = set()
        lines = ["package p;"]
        for _ in range(3):
            lines.append("  " + self.declare(package, taken, "package"))
        lines += ["endpackage", "module top;"]
        module = {}
        if rng.random() < 0.7:
            lines.append("  import p::*;")
            module = dict(package)
        module, declarations, statements = self.body(module, "module")
        # Explicit package scope never depends on the module's names.
        name = rng.choice(sorted(package))
        if package[name] == "type":
            declarations.append(f"int s0[p::{name}];")
            statements += [f"s0[p::{name}'(1)] = 1;", self.show("s0.num()", 1)]
        else:
            declarations.append(f"int s0[2][p::{name}];")
            statements.append(self.show("$size(s0, 2)", package[name]))
        calls = []
        # Classes: a base's names hide those outside the derived class.
        base, base_text, base_use = self.body(module, "class")
        lines_class = ["  class Base;"]
        lines_class += ["    " + t for t in base_text]
        lines_class += ["    function void show();"] + ["      " + t for t in base_use] + ["    endfunction", "  endclass"]
        _, derived_text, derived_use = self.body(base, "class", 1)
        lines_class += ["  class Derived extends Base;"] + ["    " + t for t in derived_text]
        lines_class += ["    function void more();"] + ["      " + t for t in derived_use] + ["    endfunction", "  endclass",
                                                                                   "  Derived d = new;"]
        calls += ["d.show();", "d.more();"]
        functions = []
        for index in range(2):
            _, text, use = self.body(module, "function")
            functions += [f"  function automatic void f{index}();"] + ["    " + t for t in text]
            functions += ["    " + t for t in use] + ["  endfunction"]
            calls.append(f"f{index}();")
        blocks = []
        for index in range(2):
            _, text, use = self.body(module, "generate")
            blocks += [f"  if (1) begin : g{index}"] + ["    " + t for t in text]
            blocks += [f"    initial begin #{index + 2};"] + ["      " + t for t in use] + ["    end", "  end"]
        lines += ["  " + t for t in declarations] + lines_class + functions + blocks
        lines += ["  initial begin", "    #1;"] + ["    " + t for t in statements + calls] + ["  end"]
        lines += ["  initial begin : b"] + ["    " + t for t in self.block(module)] + ["  end", "endmodule"]
        return "\n".join(line for line in lines if line.strip()) + "\n"

    def block(self, module):
        _, text, use = self.body(module, "block", 1)
        return text + ["#9;"] + use


def run(fsim, work, seed, engine):
    design = Design(seed)
    text = design.text()
    folder = pathlib.Path(tempfile.mkdtemp(dir=work))
    source = folder / "d.sv"
    source.write_text(text)
    output = ""
    for command in (["compile", str(source)], ["elaborate", "-q", "--top", "top"], ["simulate", "--engine", engine]):
        done = subprocess.run([fsim, *command], cwd=folder, capture_output=True, text=True, timeout=120, check=False)
        output = done.stdout + done.stderr
        if done.returncode != 0:
            return seed, "refused", source, [l for l in output.splitlines() if "error" in l][:2]
    got = sorted(line for line in output.splitlines() if line.startswith("r"))
    want = sorted(design.expected)
    if got == want:
        return seed, "right", source, []
    return seed, "wrong", source, [f"want {w}, got {g}" for w, g in zip(want, got) if w != g][:3]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fsim", required=True)
    parser.add_argument("--work", required=True)
    parser.add_argument("--count", type=int, default=100)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--jobs", type=int, default=4)
    options = parser.parse_args()
    totals = {"right": 0, "wrong": 0, "refused": 0}
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        jobs = [pool.submit(run, options.fsim, options.work, options.seed + index, ("v4", "interpreter")[index % 2])
                for index in range(options.count)]
        for job in jobs:
            seed, verdict, source, notes = job.result()
            totals[verdict] += 1
            if verdict != "right":
                print(seed, verdict, source, *notes, sep="\n  ")
    print(f"{totals['right']} of {options.count} right, {totals['wrong']} wrong, {totals['refused']} refused")
    return 1 if totals["wrong"] else 0


if __name__ == "__main__":
    sys.exit(main())
