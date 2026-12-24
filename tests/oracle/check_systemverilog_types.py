#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Checks which SystemVerilog types match, on generated designs.

Each design writes six types, some of them the same type in another form:
through typedefs of a package, a module, a class or a type parameter, with
computed bounds, or with another keyword of the same type. IEEE 1800-2023
6.22.1 decides which match; here the generator knows it from the way it
built them. Two observations must agree with it: `type(a) == type(b)`, and
the static counter of `C#(a)` and `C#(b)`, which is one variable exactly
when the types match (8.25).

    check_systemverilog_types.py --fsim build/fsim --work /tmp/w --count 300
"""

import random
import re
import sys

import generated_designs

TYPES = 6
ATOMS = {"byte": ("bit", True, 8), "shortint": ("bit", True, 16),
    "int": ("bit", True, 32), "longint": ("bit", True, 64),
    "integer": ("logic", True, 32), "time": ("logic", False, 64)}
PLAIN = ("real", "shortreal", "string", "event", "chandle")
NOMINAL = ("E1", "E2", "S1", "S2", "U1", "K1")


class Writer:
    """The types of one design. A type is its identity, the text that names
    it and the unpacked dimensions a declarator would add."""

    def __init__(self):
        self.lines = {"package": [], "class": [], "module": []}
        self.names = 0

    def number(self, value):
        """A constant with this value."""
        return random.choice([str(value), f"{value - 1}+1", f"P{value}"
            if value in (3, 7) else str(value), f"W-{8 - value}"
            if value < 8 else str(value)])

    def dimension(self, left, right):
        return f"[{self.number(left)}:{self.number(right)}]"

    def bounds(self):
        while True:
            left, right = random.randrange(0, 9), random.randrange(0, 9)
            if left != right:
                return left, right

    def identity(self):
        """A random type's identity."""
        kind = random.random()
        if kind < 0.25:
            state, sign, width = random.choice(list(ATOMS.values()))
            base = ("vector", state, random.choice((sign, sign, not sign)),
                ((width - 1, 0),))
        elif kind < 0.6:
            dims = tuple(self.bounds() for _ in range(random.choice((1, 1, 2))))
            sign = len(dims) == 1 and random.random() < 0.3
            base = ("vector", random.choice(("bit", "logic")), sign, dims)
        elif kind < 0.7:
            base = ("plain", random.choice(PLAIN))
        elif kind < 0.9:
            base = ("nominal", random.choice(NOMINAL))
        else:
            base = ("class", random.choice((3, 4)), random.choice((0, 1)))
        unpacked = ()
        if random.random() < 0.4 and base != ("plain", "event"):
            unpacked = tuple(self.unpacked()
                for _ in range(random.choice((1, 1, 2))))
        return base, unpacked

    def unpacked(self):
        kind = random.random()
        if kind < 0.4:
            return ("fixed", *self.bounds())
        if kind < 0.55:
            return ("size", random.randrange(2, 6))
        if kind < 0.7:
            return ("dynamic",)
        if kind < 0.85:
            return ("queue", None)
        return ("map", random.choice(("int", "string", "byte", "K1")))

    @staticmethod
    def key(identity):
        base, unpacked = identity
        return base, tuple(("fixed", 0, item[1] - 1) if item[0] == "size"
            else item for item in unpacked)

    def base(self, base):
        """One way to write a type without unpacked dimensions."""
        if base[0] == "plain":
            return random.choice(("real", "realtime")) \
                if base[1] == "real" else base[1]
        if base[0] == "nominal":
            return base[1]
        if base[0] == "class":
            value = random.choice((str(base[1]), f"{base[1] - 1}+1",
                f".N({base[1]})"))
            if base[2]:
                return "D#(" + (value + ", byte" if "." not in value
                    else value + ", .T(byte)") + ")"
            return f"D#({value})"
        _, state, sign, dims = base
        keyword = random.choice(("logic", "reg")) if state == "logic" else "bit"
        for name, (atom_state, atom_sign, width) in ATOMS.items():
            if dims == ((width - 1, 0),) and state == atom_state \
                    and random.random() < 0.6:
                if sign != atom_sign:
                    return name + (" signed" if sign else " unsigned")
                return name + random.choice(
                    ("", " signed" if sign else " unsigned"))
        text = keyword + (" signed" if sign
            else random.choice(("", "", " unsigned")))
        if len(dims) == 2 and random.random() < 0.4:
            inner = self.typedef(f"{keyword} {self.dimension(*dims[1])}", "")
            return f"{inner} {self.dimension(*dims[0])}"
        return text + " " + "".join(self.dimension(*item) for item in dims)

    def declarator(self, item):
        if item[0] == "fixed":
            return self.dimension(item[1], item[2])
        if item[0] == "size":
            return random.choice((f"[{self.number(item[1])}]",
                f"[0:{self.number(item[1] - 1)}]"))
        if item[0] == "dynamic":
            return "[]"
        if item[0] == "queue":
            return "[$]" if item[1] is None else f"[$:{self.number(item[1])}]"
        index = item[1]
        if index in ("int", "byte") and random.random() < 0.5:
            index = self.typedef(self.base(
                ("vector", "bit", True, ((ATOMS[index][2] - 1, 0),))), "")
        return f"[{index}]"

    def typedef(self, text, declarator):
        """Names a type in a package, a class or the module."""
        self.names += 1
        name = f"t{self.names}"
        # A place can name what the places before it declare.
        levels = [place for place in ("package", "class", "module")
            if place == "module"
            or (place == "class" and "MOD" not in text + declarator)
            or not re.search(r"\b(MOD|KT)", text + declarator)]
        place = random.choice(levels)
        self.lines[place].append(f"typedef {text} {name}{declarator};")
        if place == "package":
            return random.choice((name, f"p::{name}"))
        if place == "class":
            return f"KT::{name}"
        self.lines[place][-1] = self.lines[place][-1].replace(name, "MOD" + name)
        return "MOD" + name

    def write(self, identity):
        base, unpacked = identity
        text = self.base(base)
        if unpacked:
            # The last dimension varies fastest: the declarator nearest the
            # element type is the innermost one (7.4.5).
            while unpacked:
                count = len(unpacked) if random.random() < 0.6 and all(
                    item[0] == "fixed" for item in unpacked) else 1
                text = self.typedef(text,
                    "".join(map(self.declarator, unpacked[-count:])))
                unpacked = unpacked[:-count]
        while random.random() < 0.35:
            text = self.typedef(text, "")
        if random.random() < 0.2:
            text = f"Pass#({text})::t"
        return text


def generate(seed, index, _options):
    random.seed(f"{seed}/{index}")
    writer = Writer()
    identities = [writer.identity() for _ in range(3)]
    chosen = [random.choice(identities) if random.random() < 0.8
        else writer.identity() for _ in range(TYPES)]
    texts = [writer.write(identity) for identity in chosen]
    keys = [writer.key(identity) for identity in chosen]
    steps, answers = [], {}
    writer.lines["module"] += [f"typedef {text} T{one};"
        for one, text in enumerate(texts)]
    for one, text in enumerate(texts):
        steps.append(f"void'(C#({text})::inc());")
    for one in range(TYPES):
        steps.append(f'$display("R{one} %0d", C#(T{one})::count);')
        answers[f"{one}"] = str(keys.count(keys[one]))
        for two in range(one):
            steps.append(f'$display("R{one}_{two} %0d",'
                f" type(T{one}) == type(T{two}));")
            answers[f"{one}_{two}"] = str(int(keys[one] == keys[two]))
    package = "\n".join(f"  {line}" for line in writer.lines["package"])
    inner = "\n".join(f"  {line}" for line in writer.lines["class"])
    module = "\n".join(f"  {line}" for line in writer.lines["module"])
    steps = "\n".join(f"    {line}" for line in steps)
    comments = "".join(
        f"// X{label} {answer}\n" for label, answer in answers.items())
    return f"""package p;
  parameter int W = 8, P3 = 3, P7 = 7;
  typedef enum {{A1, B1}} E1;
  typedef enum {{A2, B2}} E2;
  typedef struct packed {{ bit [3:0] a; }} S1;
  typedef struct packed {{ bit [3:0] a; }} S2;
  typedef union packed {{ bit [3:0] a; bit [3:0] b; }} U1;
  class K1; int x; endclass
  class D #(int N = 0, type T = int); T v; endclass
  class Pass #(type T = int); typedef T t; endclass
  class C #(type T = int);
    static int count;
    static function int inc(); count++; return count; endfunction
  endclass
{package}
endpackage
import p::*;
class KT;
{inner}
endclass
module top;
{module}
  initial begin
{steps}
  end
endmodule
{comments}""", answers


def check(path, answers, output):
    printed = dict(re.findall(r"^R(\S+) (\S+)$", output, re.M))
    return [f"{path}: R{label} is {printed.get(label, 'not printed')},"
            f" expected {answer}"
            for label, answer in answers.items()
            if printed.get(label) != answer]


if __name__ == "__main__":
    sys.exit(generated_designs.main(__doc__, "types", generate, check))
