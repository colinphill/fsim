#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generated SystemVerilog constraints with enumerated solutions.

Each design constrains two small random variables with expressions over them
and state variables, in a class constraint, in randomize() with, and in
std::randomize() with (IEEE 1800-2023 18.5, 18.7, 18.12). The solutions are
found by evaluating the constraint for every pair of values with
systemverilog_constant_model.py; each randomize must return one of them, or
0 where there is none.

    check_systemverilog_constraints.py --fsim BIN --work DIR --count N --seed S

`--write DIR` writes the designs instead.
"""

import pathlib
import random as random_module
import re
import sys

# Importing from the source tree leaves it unchanged.
sys.dont_write_bytecode = True
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import generated_designs  # noqa: E402
import systemverilog_constant_model as model  # noqa: E402

RANDOM_TYPES = [
    model.Type("bit [2:0]", 3, False, False),
    model.Type("bit [3:0]", 4, False, False),
    model.Type("bit signed [3:0]", 4, True, False),
    model.Type("bit signed [4:0]", 5, True, False),
    model.Type("bit [5:0]", 6, False, False),
    model.Type("bit", 1, False, False),
]
STATE = [
    (model.Type("byte", 8, True, False), -3),
    (model.Type("bit [3:0]", 4, False, False), 9),
    (model.Type("int", 32, True, False), -7),
    (model.Type("bit signed [5:0]", 6, True, False), 20),
    (model.Type("bit [32:0]", 33, False, False), (1 << 32) + 5),
    (model.Type("int", 32, True, False), 3),
    (model.Type("int unsigned", 32, False, False), (1 << 32) - 2),
    (model.Type("longint", 64, True, False), -(1 << 40)),
    (model.Type("bit [79:0]", 80, False, False), (1 << 79) + 3),
]
CALLS = 4


def leaf(name, declared, value):
    return model.Leaf(
        name, model.bits(value, declared.width), declared.signed)


def solutions(clauses, a, b):
    """The pairs of values for which every clause is known to hold."""
    found = set()
    for first in range(1 << a.width):
        a.value = model.bits(first, a.width)
        for second in range(1 << b.width):
            b.value = model.bits(second, b.width)
            states = [clause.digits()[0] for clause in clauses]
            if not model.known(states):
                # A division by zero gives x (11.4.3).
                raise model.Skip
            if all(states):
                found.add((first, second))
    return found


def generate(seed, index, options):
    del options
    random = random_module.Random(seed * 100003 + index)
    types = random.choice(RANDOM_TYPES), random.choice(RANDOM_TYPES)
    a, b = (leaf(name, declared, 0) for name, declared in zip("ab", types))
    state = random.sample(STATE, 2)
    constants = [leaf(name, declared, value)
                 for name, (declared, value) in zip("st", state)]
    leaves = [a, a, a, b, b] + constants + [model.Fill(1)]

    def operand():
        return model.random_expression(
            random, leaves, random.choice([0, 1, 1, 2]), False)

    while True:
        try:
            clauses = [model.Comparison(random.choice(
                ["==", "==", "!=", "<", "<=", ">", ">="]),
                operand(), operand()) for _ in range(random.choice([1, 1, 2]))]
            text = " ".join(f"{clause.text[1:-1]};" for clause in clauses)
            if re.search(r"\b[ab]\b", text):
                found = solutions(clauses, a, b)
                break
        except model.Skip:
            continue

    fields = f"{types[0].text} a; rand {types[1].text} b;"
    constant_text = " ".join(
        f"{declared.text} {name} = {declared.width}'"
        f"{'s' if declared.signed else ''}h"
        f"{value & ((1 << declared.width) - 1):x};"
        for name, (declared, value) in zip("st", state))
    design = f"""// {len(found)} solutions
class C; rand {fields} {constant_text} constraint c {{ {text} }} endclass
class D; rand {fields} endclass
module top;
  C o; D d; int ok; {constant_text}
  {types[0].text} a; {types[1].text} b;
  initial begin
    o = new; d = new;
    repeat ({CALLS}) begin
      ok = o.randomize(); $display("class %0d %h %h", ok, o.a, o.b);
    end
    repeat ({CALLS}) begin
      ok = d.randomize() with {{ {text} }};
      $display("inline %0d %h %h", ok, d.a, d.b);
    end
    repeat ({CALLS}) begin
      ok = std::randomize(a, b) with {{ {text} }};
      $display("scope %0d %h %h", ok, a, b);
    end
    $finish;
  end
endmodule
"""
    return design, found


def check(path, found, output):
    problems = []
    for form in ("class", "inline", "scope"):
        calls = re.findall(rf"^{form} (\d+) (\S+) (\S+)$", output, re.M)
        if len(calls) != CALLS:
            problems.append(f"{path}: {form}: {len(calls)} results printed")
        for ok, first, second in calls:
            if ok == "0" and found:
                problems.append(f"{path}: {form}: no solution found")
            elif ok != "0" and (int(first, 16), int(second, 16)) not in found:
                problems.append(
                    f"{path}: {form}: {first}, {second} is no solution")
    return problems


if __name__ == "__main__":
    sys.exit(generated_designs.main(__doc__, "constraints", generate, check))
