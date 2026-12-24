#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generated designs: the expressions of covergroups.

Coverpoint expressions, `iff` guards of coverpoints, bins, crosses and cross
bins, constructor and sample formals and sampling events (IEEE 1800-2023
19.3, 19.5, 19.6, 19.8). The generator evaluates every expression itself, with
the widths and signs of 11.6 and 11.8, keeps its own set of the bins each
sample hits, and compares the coverage the design prints.

With --classes the covergroup is one of a class (19.4): each object has its own
variables and its own coverage.
"""
import argparse
import concurrent.futures
import pathlib
import random
import subprocess
import sys
import tempfile

# name: (type, width, signed)
VARIABLES = {
    "i": ("int", 32, True),
    "s": ("byte", 8, True),
    "u": ("bit [3:0]", 4, False),
    "w": ("logic [11:0]", 12, False),
    "e": ("bit", 1, False),
}


def fit(value, width, signed):
    value &= (1 << width) - 1
    return value - (1 << width) if signed and value >> (width - 1) else value


class Node:
    """An expression: its text, self-determined type and value function."""

    def __init__(self, text, width, signed, value):
        self.text, self.width, self.signed, self.value = text, width, signed, value

    def own(self, values):
        return self.value(values, self.width, self.signed)


def name(text, width, signed):
    return Node(text, width, signed, lambda values, w, s: fit(fit(values[text], width, signed and s), w, s))


def number(value):
    return Node(str(value), 32, True, lambda values, w, s: fit(value, w, s))


def binary(operator, left, right):
    width, signed = max(left.width, right.width), left.signed and right.signed
    work = {"+": lambda a, b: a + b, "-": lambda a, b: a - b, "*": lambda a, b: a * b,
            "&": lambda a, b: a & b, "|": lambda a, b: a | b, "^": lambda a, b: a ^ b}[operator]
    return Node(f"({left.text} {operator} {right.text})", width, signed,
                lambda v, w, s: fit(work(left.value(v, w, s), right.value(v, w, s)), w, s))


def compare(operator, left, right):
    width, signed = max(left.width, right.width), left.signed and right.signed
    work = {"==": lambda a, b: a == b, "!=": lambda a, b: a != b, "<": lambda a, b: a < b,
            "<=": lambda a, b: a <= b, ">": lambda a, b: a > b, ">=": lambda a, b: a >= b}[operator]
    return Node(f"({left.text} {operator} {right.text})", 1, False,
                lambda v, w, s: int(work(left.value(v, width, signed), right.value(v, width, signed))))


def logical(operator, left, right):
    work = (lambda a, b: a and b) if operator == "&&" else (lambda a, b: a or b)
    return Node(f"({left.text} {operator} {right.text})", 1, False,
                lambda v, w, s: int(bool(work(left.own(v), right.own(v)))))


def negate(operand):
    return Node(f"!{operand.text}", 1, False, lambda v, w, s: int(not operand.own(v)))


def cast(operand):
    return Node(f"int'({operand.text})", 32, True,
                lambda v, w, s: fit(fit(operand.value(v, max(32, operand.width), operand.signed), 32, True), w, s))


def choose(condition, left, right):
    width, signed = max(left.width, right.width), left.signed and right.signed
    return Node(f"({condition.text} ? {left.text} : {right.text})", width, signed,
                lambda v, w, s: (left if condition.own(v) else right).value(v, w, s))


def member(low, field):
    return Node(field, 4, False, lambda v, w, s: (v["r"] >> low) & 15)


def bit(width):
    # `w[u]`: a bit of the 12-bit variable, 0 is written for out of range.
    return Node("w[u % 12]", 1, False, lambda v, w, s: (v["w"] >> (v["u"] % 12)) & 1)


class Design:
    def __init__(self, seed, classes=False):
        self.classes = classes
        self.random = random.Random(seed)
        self.expected = []

    def leaf(self, names):
        rng = self.random
        pick = rng.random()
        if pick < 0.2:
            return number(rng.randint(0, 9))
        if pick < 0.3:
            return rng.choice((member(4, "r.h"), member(0, "r.l")))
        if pick < 0.35:
            return bit(12)
        text = rng.choice(sorted(names))
        return name(text, *names[text])

    def value(self, names, depth=2):
        rng = self.random
        if depth == 0 or rng.random() < 0.3:
            return self.leaf(names)
        pick = rng.random()
        if pick < 0.6:
            return binary(rng.choice("+-*&|^"), self.value(names, depth - 1), self.value(names, depth - 1))
        if pick < 0.75:
            return cast(self.value(names, depth - 1))
        if pick < 0.85:
            return choose(self.truth(names, 1), self.value(names, depth - 1), self.value(names, depth - 1))
        return self.leaf(names)

    def truth(self, names, depth=2):
        rng = self.random
        pick = rng.random()
        if depth == 0 or pick < 0.15:
            return self.leaf(names)
        if pick < 0.65:
            return compare(rng.choice(("==", "!=", "<", "<=", ">", ">=")), self.value(names, 1), self.value(names, 1))
        if pick < 0.8:
            return negate(self.truth(names, depth - 1))
        return logical(rng.choice(("&&", "||")), self.truth(names, depth - 1), self.truth(names, depth - 1))

    def guard(self, names, chance):
        if self.random.random() >= chance:
            return "", None
        node = self.truth(names)
        return f" iff ({node.text})", node

    def text(self):
        rng = self.random
        names = {key: value[1:] for key, value in VARIABLES.items()}
        # Constructor formals: `k` a value, `x` a reference to `i`.
        constructor = rng.random() < 0.5
        procedural = rng.random() < 0.45
        event = not procedural and not self.classes and rng.random() < 0.5
        instances = ["g0"]
        scope = dict(names)
        header = "covergroup cg"
        if constructor:
            header += "(input byte k)" if self.classes else "(input byte k, ref int x)"
            scope["k"] = (8, True)
            if not self.classes:
                scope["x"] = (32, True)
            if not event and rng.random() < 0.5:
                instances.append("g1")
        if procedural:
            # A sample formal may have the name of a module variable.
            header += " with function sample(input bit [3:0] f, int i = 5)"
            scope["f"] = (4, False)
        edge, event_guard = "", None
        if event:
            edge = rng.choice(("posedge", "negedge", ""))
            note, event_guard = self.guard({k: v for k, v in scope.items() if k != "x"}, 0.5)
            header += f" @({edge} clk{note})"
        points, body = [], []
        for index in range(rng.randint(1, 3)):
            node = self.value(scope)
            if node.width < 4 or node.text.isdigit():
                node = cast(node)
            note, own = self.guard(scope, 0.6)
            if rng.random() < 0.5:
                size = rng.randint(2, 8)
                shared, inner = self.guard(scope, 0.4)
                bins = [(set([v]), inner) for v in range(size)]
                written = [f"bins b[] = {{[0:{size - 1}]}}{shared};"]
            else:
                bins, written = [], []
                for number_of, first in enumerate(range(0, 8, 2)):
                    shared, inner = self.guard(scope, 0.5)
                    bins.append(({first, first + 1}, inner))
                    written.append(f"bins b{number_of} = {{{first}, {first + 1}}}{shared};")
            points.append((node, own, bins))
            body.append(f"c{index}: coverpoint {node.text}{note} {{ {' '.join(written)} }}")
        cross = None
        if len(points) > 1 and rng.random() < 0.7:
            note, own = self.guard(scope, 0.6)
            cross = own
            body.append(f"x0: cross c0, c1{note};")
            has_cross = True
        else:
            has_cross = False
        # Each object of a class has its own variables; a module's are shared.
        states = {instance: dict.fromkeys([*names, "r"], 0) for instance in instances}
        if not self.classes:
            states = dict.fromkeys(instances, states["g0"])
        latched, hits = {}, {}
        lines = ["module top;", "  bit clk;"]
        if self.classes:
            base = rng.random() < 0.4
            lines.append("  class col;")
        lines.append("  struct packed { bit [3:0] h, l; } r;")
        lines += [f"  {kind} {key} = 0;" for key, (kind, _, _) in VARIABLES.items()]
        lines += [f"  {header};", "    option.per_instance = 1;"] + ["    " + t for t in body] + ["  endgroup"]
        if self.classes:
            formal, actual = ("byte v", "v") if constructor else ("", "")
            lines += [f"  function new({formal}); cg = new({actual}); endfunction"]
            if not procedural:
                lines += ["  function void take(); cg.sample(); endfunction"]
            lines += ["  endclass"]
            if base:
                lines += [f"  class der extends col; function new({formal}); super.new({actual}); endfunction endclass"]
            lines += [f"  {'der' if base else 'col'} {', '.join(instances)};"]
        else:
            lines += [f"  cg {', '.join(instances)};"]
        statements = []

        def assign(instance):
            state = states[instance]
            owner = f"{instance}." if self.classes else ""
            for key in rng.sample(sorted(state), rng.randint(2, 4)):
                if key == "r":
                    state[key] = rng.randint(0, 255)
                    statements.append(f"{owner}r = {state[key]};")
                    continue
                _, width, signed = VARIABLES[key]
                low, high = (-6, 9) if signed else (0, min(15, (1 << width) - 1))
                state[key] = rng.randint(low, high)
                statements.append(f"{owner}{key} = {state[key]};")

        if not self.classes:
            assign("g0")
        for instance in instances:
            state = states[instance]
            hits[instance] = ([set() for _ in points], set())
            if constructor and self.classes:
                latched[instance] = rng.randint(-3, 9)
                statements.append(f"{instance} = new({latched[instance]});")
            elif constructor:
                latched[instance] = rng.randint(-3, 9)
                statements.append(f"u = {latched[instance] & 15};")
                state["u"] = latched[instance] & 15
                latched[instance] = state["u"]
                statements.append(f"{instance} = new(u, i);")
            else:
                statements.append(f"{instance} = new;")

        def sample(instance, formals):
            values = dict(states[instance])
            if constructor:
                values["k"], values["x"] = latched[instance], values["i"]
            if event_guard is not None and not event_guard.own(values):
                return
            values.update(formals)
            found = []
            for index, (node, own, bins) in enumerate(points):
                hit = None
                if own is None or own.own(values):
                    value = node.own(values)
                    for number_of, (members, inner) in enumerate(bins):
                        if value in members and (inner is None or inner.own(values)):
                            hit = number_of
                if hit is not None:
                    hits[instance][0][index].add(hit)
                found.append(hit)
            if has_cross and None not in found[:2] and (cross is None or cross.own(values)):
                hits[instance][1].add(tuple(found[:2]))

        shadow = False
        for _ in range(rng.randint(6, 14)):
            instance = rng.choice(instances)
            assign(instance)
            group = f"{instance}.cg" if self.classes else instance
            if event:
                statements.append("#1 clk = 1;")
                if edge != "negedge":
                    sample(instance, {})
                statements.append("#1 clk = 0;")
                if edge != "posedge":
                    sample(instance, {})
                statements.append("#1;")
            elif procedural:
                given = rng.randint(0, 40)
                style = rng.random()
                if style < 0.3:
                    statements.append(f"{group}.sample({given});")
                    sample(instance, {"f": given & 15, "i": 5})
                else:
                    other = rng.randint(-4, 9)
                    call = f"{given}, {other}" if style < 0.6 else f".i({other}), .f({given})"
                    statements.append(f"{group}.sample({call});")
                    sample(instance, {"f": given & 15, "i": other})
            elif not self.classes and rng.random() < 0.4 and instance == "g0":
                shadow = True
                statements.append(f"hidden({rng.randint(0, 9)}, 0);")
                sample(instance, {})
            else:
                method = "take" if self.classes and rng.random() < 0.5 else "sample"
                statements.append(f"{instance if method == 'take' else group}.{method}();")
                sample(instance, {})
        if shadow:
            # The caller's names hide the module's, not the covergroup's.
            lines.append("  function automatic void hidden(int i, bit e); g0.sample(); endfunction")
        for instance in instances:
            item = f"{instance}.cg" if self.classes else instance
            for index, (_, _, bins) in enumerate(points):
                self.show(statements, f"{item}.c{index}", len(hits[instance][0][index]), len(bins))
            if has_cross:
                self.show(statements, f"{item}.x0", len(hits[instance][1]),
                          len(points[0][2]) * len(points[1][2]))
        lines += ["  initial begin"] + ["    " + t for t in statements] + ["  end", "endmodule"]
        return "\n".join(lines) + "\n"

    def show(self, statements, item, covered, total):
        self.expected.append(f"r {item} {100.0 * covered / total:.2f}")
        statements.append(f'$display("r {item} %0.2f", {item}.get_inst_coverage());')


def run(fsim, work, seed, engine, classes):
    design = Design(seed, classes)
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
    got = [line for line in output.splitlines() if line.startswith("r ")]
    if got == design.expected:
        return seed, "right", source, []
    return seed, "wrong", source, [f"want {w}, got {g}" for w, g in zip(design.expected, got) if w != g][:3]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fsim", required=True)
    parser.add_argument("--work", required=True)
    parser.add_argument("--count", type=int, default=100)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--classes", action="store_true")
    options = parser.parse_args()
    totals = {"right": 0, "wrong": 0, "refused": 0}
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        jobs = [pool.submit(run, options.fsim, options.work, options.seed + index, ("v4", "interpreter")[index % 2],
                            options.classes)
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
