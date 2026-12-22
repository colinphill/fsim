#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generated SystemVerilog nets with computed values.

Every design has nets of all resolved types with several drivers of random
strengths. IEEE 1800-2023 28.12: a source is a set of strengths, an unknown
value being every strength between its 0 and its 1; the stronger of two sources
wins, and only sources of one strength are combined by the net type (28.12.4).
The model walks through these sets one strength at a time.
"""

import random
import re
import sys

import generated_designs

STRENGTHS = {"highz": 0, "weak": 3, "pull": 5, "strong": 6, "supply": 7}
KINDS = ["wire", "tri", "wand", "triand", "wor", "trior", "tri0", "tri1"]
PULLS = {"tri0": -5, "tri1": 5}
NETS, STEPS, WIDTH = 8, 6, 8


def source(value, zero, one):
    if value == "0":
        return {-STRENGTHS[zero]}
    if value == "1":
        return {STRENGTHS[one]}
    if value == "x":
        return set(range(-STRENGTHS[zero], STRENGTHS[one] + 1))
    return {0}


def combined(left, right, kind):
    result = set()
    for first in left:
        for second in right:
            if abs(first) != abs(second):
                result.add(max(first, second, key=abs))
            elif first == second:
                result.add(first)
            elif kind in ("wand", "triand"):
                result.add(-abs(first))
            elif kind in ("wor", "trior"):
                result.add(abs(first))
            else:
                result |= set(range(-abs(first), abs(first) + 1))
    return result


def net_value(strengths):
    if strengths == {0}:
        return "z"
    if all(strength < 0 for strength in strengths):
        return "0"
    return "1" if all(strength > 0 for strength in strengths) else "x"


def drive():
    if random.random() < 0.4:
        return "strong", "strong"
    zero, one = random.choices(list(STRENGTHS)[1:], k=2)
    if random.random() < 0.15:
        return ("highz", one) if random.random() < 0.5 else (zero, "highz")
    return zero, one


def generate(seed, index, _options):
    random.seed(f"{seed}/{index}")
    items, steps, answers = [], [], {}
    nets = []
    for net in range(NETS):
        kind = KINDS[net]
        drives = [drive() for _ in range(random.randrange(1, 5))]
        nets.append((kind, drives))
        items.append(f"  {kind} [{WIDTH - 1}:0] n{net};")
        for number, (zero, one) in enumerate(drives):
            name = f"d{net}_{number}"
            items.append(f"  logic [{WIDTH - 1}:0] {name};")
            items.append(f"  assign ({zero}0, {one}1) n{net} = {name};")
    for step in range(STEPS):
        for net, (kind, drives) in enumerate(nets):
            values = ["".join(random.choices("01xz", (4, 4, 2, 2), k=WIDTH))
                for _ in drives]
            steps += [f"    d{net}_{number} = {WIDTH}'b{value};"
                for number, value in enumerate(values)]
            bits = ""
            for bit in range(WIDTH):
                total = {PULLS.get(kind, 0)}
                for value, strengths in zip(values, drives):
                    total = combined(
                        total, source(value[bit], *strengths), kind)
                bits += net_value(total)
            answers[f"{step}{net}"] = bits
        steps.append("    #1;")
        steps += [f'    $display("R{step}{net} %b", n{net});'
            for net in range(NETS)]
    lines = "\n".join(items + ["  initial begin"] + steps + ["  end"])
    comments = "".join(
        f"// X{label} {answer}\n" for label, answer in answers.items())
    return f"module top;\n{lines}\nendmodule\n{comments}", answers


def check(path, answers, output):
    printed = dict(re.findall(r"^R(\d+) (\S+)$", output, re.M))
    return [f"{path}: R{label} is {printed.get(label, 'not printed')},"
            f" expected {answer}"
            for label, answer in answers.items()
            if printed.get(label) != answer]


if __name__ == "__main__":
    sys.exit(generated_designs.main(__doc__, "nets", generate, check))
