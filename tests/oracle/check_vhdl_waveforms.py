#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generated VHDL signal assignments with computed events.

Every design has processes that make several assignments to a signal in one
activation, with inertial delay, a rejection limit or transport delay, and with
one or more waveform elements. The model edits a list of transactions per
scalar subelement by rules a), b) and 1) to 5) of IEEE 1076-2008 10.5.2.2, and
applies them in the simulation cycles of 14.7.5.3. A transaction at the current
time is an old one for the next assignment of the same activation.
"""

import random
import re
import sys

import generated_designs

HEADER = """\
library ieee;
use ieee.std_logic_1164.all;
use std.textio.all;
"""


class Kind:
    """A type: its declaration, its values and their scalar subelements."""

    def __init__(self, name, mark, declaration, scalars, text, show,
            parts=()):
        self.name = name
        self.mark = mark
        self.declaration = declaration
        self.scalars = scalars  # one list of values per scalar subelement
        self.text = text        # the source of a value
        self.show = show        # the printed string of signal `s`
        # The subelements assigned by themselves: the suffix of the name, the
        # scalars it denotes and the source of its value.
        self.parts = parts

    def value(self, previous):
        fresh = tuple(random.choice(values) for values in self.scalars)
        return tuple(old if random.random() < 0.4 else new
            for old, new in zip(previous, fresh))


KINDS = [
    Kind("bit", "bit", "", ["01"], lambda v: f"'{v[0]}'", "to_string(s)"),
    Kind("std", "std_logic", "", ["01XZH"], lambda v: f"'{v[0]}'",
        "to_string(s)"),
    Kind("integer", "integer", "", [[0, 1, 2, 3, -7, 1000]],
        lambda v: str(v[0]), "to_string(s)"),
    Kind("enumeration", "color", "    type color is (red, green, blue);\n",
        [["red", "green", "blue"]], lambda v: v[0], "to_string(s)"),
    Kind("vector", "std_logic_vector(3 downto 0)", "", ["01X"] * 4,
        lambda v: '"' + "".join(v) + '"', "to_string(s)"),
    Kind("record", "pair",
        "    type pair is record a : integer; b : bit; end record;\n",
        [[0, 1, 2, 3, 6], "01"], lambda v: f"({v[0]}, '{v[1]}')",
        'to_string(s.a) & "," & to_string(s.b)',
        [(".a", [0], lambda v: str(v[0])), (".b", [1], lambda v: f"'{v[0]}'")]),
    Kind("integers", "row", "    type row is array (0 to 2) of integer;\n",
        [[0, 1, 2, 3, 6]] * 3,
        lambda v: "(" + ", ".join(str(entry) for entry in v) + ")",
        '"" & to_string(s(0)) & "," & to_string(s(1)) & "," & to_string(s(2))',
        [(f"({index})", [index], lambda v: str(v[0])) for index in range(3)]
        + [("(1 to 2)", [1, 2], lambda v: f"({v[0]}, {v[1]})")]),
    Kind("records", "rows",
        "    type color is (red, green, blue);\n"
        "    type part is record a : bit; c : color; n : integer; end record;\n"
        "    type rows is array (1 downto 0) of part;\n",
        ["01", ["red", "green", "blue"], [0, 1, 2, 3, 6]] * 2,
        lambda v: f"(('{v[0]}', {v[1]}, {v[2]}), ('{v[3]}', {v[4]}, {v[5]}))",
        " & \",\" & ".join(f"to_string(s({index}).{name})"
            for index in (1, 0) for name in "acn"),
        [("(1)", [0, 1, 2], lambda v: f"('{v[0]}', {v[1]}, {v[2]})"),
            ("(0)", [3, 4, 5], lambda v: f"('{v[0]}', {v[1]}, {v[2]})"),
            ("(1).n", [2], lambda v: str(v[0])),
            ("(0).c", [4], lambda v: v[0])]),
]


def shown(kind, value):
    joint = "" if kind.name == "vector" else ","
    return joint.join(str(scalar) for scalar in value)


def edited(old, new, limit):
    """The waveform of one scalar after an assignment: `old` and `new` are
    lists of (time, value), `limit` the rejection limit, None for transport."""
    kept = [entry for entry in old if entry[0] < new[0][0]]     # a)
    result = kept + new                                         # b)
    if limit is None:
        return result
    marked = [False] * len(kept) + [True] * len(new)            # 1)
    for index, (time, _) in enumerate(kept):                    # 2)
        marked[index] = time < new[0][0] - limit
    changed = True
    while changed:                                              # 3)
        changed = False
        for index in range(len(result) - 1):
            if (not marked[index] and marked[index + 1]
                    and result[index][1] == result[index + 1][1]):
                marked[index] = changed = True
    return [entry for entry, mark in zip(result, marked) if mark]


def process(number, kind):
    """The source of a block with one driver, and the events it makes."""
    value = tuple(values[0] for values in kind.scalars)
    source = [f"  b{number}: block"]
    if kind.declaration:
        source.append(kind.declaration.rstrip())
    source += [f"    signal s : {kind.mark} := {kind.text(value)};",
        "  begin", "    process begin"]
    pending = [[] for _ in kind.scalars]
    events = []
    last = value
    now = 0

    def mature(until):
        # The cycles up to `until`: each applies the transactions of its time.
        nonlocal value
        while True:
            times = [entries[0][0] for entries in pending if entries]
            if not times or min(times) > until:
                return
            time = min(times)
            after = list(value)
            for index, entries in enumerate(pending):
                if entries and entries[0][0] == time:
                    after[index] = entries.pop(0)[1]
            if tuple(after) != value:
                value = tuple(after)
                events.append((time, shown(kind, value)))

    for _ in range(8):
        for _ in range(random.choice([1, 2, 2, 3])):
            count = random.choice([1, 1, 1, 2, 3])
            delays = sorted(random.sample(range(0, 7), count))
            if random.random() < 0.4:
                delays[0] = 0
            values = []
            for _ in delays:
                last = kind.value(last)
                values.append(last)
            mechanism, limit = "", delays[0]
            choice = random.random()
            if choice < 0.2:
                mechanism, limit = "transport ", None
            elif choice < 0.45:
                limit = random.randrange(0, delays[0] + 1)
                mechanism = f"reject {limit} ns inertial "
            suffix, scalars, text = "", range(len(kind.scalars)), kind.text
            if kind.parts and random.random() < 0.4:
                suffix, scalars, text = random.choice(kind.parts)
            waveform = ", ".join(
                text([entry[index] for index in scalars]) + ("" if delay == 0 and random.random() < 0.7
                    else f" after {delay} ns")
                for entry, delay in zip(values, delays))
            source.append(f"      s{suffix} <= {mechanism}{waveform};")
            for index in scalars:
                new = [(now + delay, entry[index])
                    for delay, entry in zip(delays, values)]
                pending[index] = edited(pending[index], new, limit)
        step = random.choice([0, 0, 1, 2, 3, 5, 9])
        source.append(f"      wait for {step} ns;")
        now += step
        mature(now)
    source += ["      wait;", "    end process;",
        "    process (s)", "      variable l : line;", "    begin",
        f'      write(l, string\'("R{number} " & to_string(now / 1 ns) & " ")'
        f" & {kind.show});",
        "      writeline(output, l);", "    end process;", "  end block;"]
    first = tuple(values[0] for values in kind.scalars)
    mature(10**9)
    return "\n".join(source), [(0, shown(kind, first))] + events


def generate(seed, index, _options):
    random.seed(f"{seed}/{index}")
    blocks, answers = [], {}
    for number, kind in enumerate(random.choices(KINDS, k=6)):
        source, events = process(number, kind)
        blocks.append(source)
        answers[str(number)] = [f"{time} {value}" for time, value in events]
    comments = "".join(f"-- {label}: {'; '.join(events)}\n"
        for label, events in answers.items())
    body = "\n".join(blocks)
    return (f"{HEADER}entity top is end;\narchitecture a of top is\nbegin\n"
        f"{body}\nend;\n{comments}"), answers


def check(path, answers, output):
    problems = []
    for label, events in answers.items():
        printed = re.findall(rf"^R{label} (.*)$", output, re.M)
        if printed != events:
            problems.append(f"{path}: signal {label} has the events"
                            f" {'; '.join(printed)}, expected"
                            f" {'; '.join(events)}")
    return problems


if __name__ == "__main__":
    sys.exit(generated_designs.main(
        __doc__, "waveforms", generate, check, suffix=".vhd"))
