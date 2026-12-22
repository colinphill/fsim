#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generated SystemVerilog delays with computed times.

Every design has modules with their own time unit and time precision, in a
simulation that resolves 1 ps. A delay is written as a literal, a time literal,
a parameter, an expression or a variable, in a delay control, an assignment, a
net, a gate and a module path. IEEE 1800-2023 3.14.1: it is rounded to the time
precision of its module, whatever finer precision the simulation has.
"""

import fractions
import random
import re
import sys

import generated_designs

UNITS = {"1ps": 1, "10ps": 10, "100ps": 100, "1ns": 1000, "10ns": 10000,
    "100ns": 100000}
FORMS = ["literal", "parenthesized", "time literal", "localparam",
    "parameter", "sum", "real variable", "shortreal variable", "product",
    "function", "integer variable", "integer parameter", "nonblocking",
    "nonblocking variable", "intra assignment", "repeat", "net", "net literal",
    "gate", "path"]


def rounded(value, unit, precision):
    """`value` units of `unit` ps in ps, rounded to `precision` ps, halves
    away from zero (3.14.1, 6.12.1)."""
    quanta = fractions.Fraction(value) * unit / precision
    return int(quanta + fractions.Fraction(1, 2)) * precision


def delay_value(unit, precision):
    """A decimal whose nearest double rounds as the decimal does."""
    while True:
        digits = random.randrange(0, 5)
        text = f"{random.uniform(0.0, 12.0):.{digits}f}"
        if random.random() < 0.2:
            text = f"{random.randrange(0, 40) / 8}"
        text = text if "." in text else text + ".0"
        if (rounded(fractions.Fraction(text), unit, precision)
                == rounded(float(text), unit, precision)):
            return text


def module(name, first):
    unit_name, precision_name = sorted(
        random.choices(list(UNITS), k=2), key=UNITS.get, reverse=True)
    unit, precision = UNITS[unit_name], UNITS[precision_name]
    items, steps, answers = [], [], []
    for offset, form in enumerate(random.sample(FORMS, 10)):
        label = first + offset
        text = delay_value(unit, precision)
        expected = rounded(float(text), unit, precision)
        show = f'$display("R{label} [%0d]", top.now() - t0);'
        start = "#40 t0 = top.now(); "
        step = None
        if form == "literal":
            step = f"#{text} {show}"
        elif form == "parenthesized":
            step = f"#({text}) {show}"
        elif form == "time literal":
            count = random.randrange(0, 12 * unit)
            expected = rounded(
                fractions.Fraction(count, unit), unit, precision)
            step = f"#{count}ps {show}"
        elif form in ("localparam", "parameter"):
            items.append(f"  {form} real P{label} = {text};")
            step = f"#P{label} {show}"
        elif form == "sum":
            other = delay_value(unit, precision)
            expected = rounded(float(text) + float(other), unit, precision)
            step = f"#({text} + {other}) {show}"
        elif form in ("real variable", "shortreal variable"):
            kind = form.split()[0]
            text = text if kind == "real" else f"{random.randrange(0, 90) / 8}"
            expected = rounded(float(text), unit, precision)
            items.append(f"  {kind} x{label};")
            step = f"x{label} = {text}; #x{label} {show}"
        elif form == "product":
            factor = random.randrange(1, 4)
            expected = rounded(float(text) * factor, unit, precision)
            items.append(f"  real x{label}; int k{label};")
            step = (f"x{label} = {text}; k{label} = {factor}; "
                f"#(x{label} * k{label}) {show}")
        elif form == "function":
            items.append(f"  function automatic real f{label}(real v);"
                f" return v + 0.5; endfunction")
            expected = rounded(float(text) + 0.5, unit, precision)
            step = f"#(f{label}({text})) {show}"
        elif form in ("integer variable", "integer parameter"):
            count = random.randrange(0, 12)
            expected = count * unit
            kind = "int" if form.endswith("variable") else "localparam int"
            items.append(f"  {kind} n{label} = {count};")
            step = f"#n{label} {show}"
        elif form == "repeat":
            count = random.randrange(1, 4)
            expected *= count
            items.append(f"  real x{label};")
            step = f"x{label} = {text}; repeat ({count}) #x{label}; {show}"
        elif form == "intra assignment":
            items.append(f"  logic b{label};")
            step = f"b{label} = #{text} 1'b1; {show}"
        elif form in ("nonblocking", "nonblocking variable"):
            items.append(f"  logic b{label} = 1'b0; real x{label};")
            items.append(f"  always @(posedge b{label}) {show}")
            value = text if form == "nonblocking" else f"x{label}"
            step = f"x{label} = {text}; b{label} <= #{value} 1'b1;"
        else:
            items.append(f"  logic a{label} = 1'b0; wire w{label};")
            items.append(f"  localparam real P{label} = {text};")
            items.append(f"  always @(posedge w{label}) {show}")
            if form == "net":
                items.append(f"  assign #(P{label}) w{label} = a{label};")
            elif form == "net literal":
                items.append(f"  wire #{text} v{label} = a{label};")
                items.append(f"  assign w{label} = v{label};")
            elif form == "gate":
                items.append(
                    f"  buf #(P{label}, P{label}) (w{label}, a{label});")
            else:
                items.append(f"  {name}_path{label} p{label}"
                    f"(w{label}, a{label});")
                answers.append((label, expected, f"""\
module {name}_path{label}(output y, input a);
  timeunit {unit_name}; timeprecision {precision_name};
  specify
    specparam S = {text};
    (a => y) = S;
  endspecify
  buf (y, a);
endmodule
"""))
            step = f"a{label} = 1'b1;"
        steps.append(f"    {start}{step}")
        if form != "path":
            answers.append((label, expected, ""))
    body = "\n".join(items + ["  initial begin"] + steps + ["  end"])
    text = "".join(extra for _, _, extra in answers)
    return (f"{text}module {name};\n  timeunit {unit_name}; "
        f"timeprecision {precision_name};\n  longint t0;\n{body}\nendmodule\n",
        [(label, expected) for label, expected, _ in answers])


def generate(seed, index, _options):
    random.seed(f"{seed}/{index}")
    modules, answers = [], []
    for number in range(3):
        text, expected = module(f"m{number}", 10 * number)
        modules.append(text)
        answers += expected
    instances = "\n".join(f"  m{number} u{number}();" for number in range(3))
    text = "".join(modules) + f"""\
module top;
  timeunit 1ps; timeprecision 1ps;
  function automatic longint now(); return $time; endfunction
{instances}
endmodule
"""
    comments = "".join(f"// X{label} [{expected}]\n"
        for label, expected in sorted(answers))
    return text + comments, answers


def check(path, answers, output):
    printed = dict(re.findall(r"^R(\d+) \[(-?\d+)\]$", output, re.M))
    return [f"{path}: R{label} is {printed.get(str(label), 'not printed')},"
            f" expected {answer}"
            for label, answer in answers
            if printed.get(str(label)) != str(answer)]


if __name__ == "__main__":
    sys.exit(generated_designs.main(__doc__, "delays", generate, check))
