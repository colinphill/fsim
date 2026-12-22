#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generated specializations of SystemVerilog classes with known answers.

Each design specializes a class with a random value, or takes the default,
for a value parameter without a type, with only a sign, or with a type
(IEEE 1800-2023 6.20.2, 8.25). The parameter is read in procedural code, in
static initializers, in a local parameter, in a type's range, as the actual
of another specialization, and in a constraint. The answers come from
systemverilog_constant_model.py.

    check_systemverilog_class_parameters.py --fsim BIN --work DIR --count N
        --seed S

`--write DIR` writes the designs instead.
"""

import pathlib
import re
import sys

# Importing from the source tree leaves it unchanged.
sys.dont_write_bytecode = True
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import generated_designs  # noqa: E402
import systemverilog_constant_model as model  # noqa: E402
from check_systemverilog_constants import Design  # noqa: E402

RANDOM_TYPES = [
    model.Type("bit [3:0]", 4, False, False),
    model.Type("bit signed [3:0]", 4, True, False),
    model.Type("byte", 8, True, False),
    model.Type("bit [7:0]", 8, False, False),
]
CALLS = 5


class Specialization(Design):
    """A class C with the parameter U, and a class D that C specializes."""

    def build(self, plain_enumeration):
        del plain_enumeration
        random = self.random
        value, declaration, parameter = self.parameter(
            "U", [model.decimal(3)])
        default, actual = random.choice(
            [("1", value.text), (value.text, "")])
        number = random.choice([5, -7, 0])
        variable = model.Leaf("i", model.bits(number, 32), True)
        constants = [parameter, parameter, parameter, model.decimal(3)]
        names = constants + [variable]

        members = []
        for index in range(2):
            initial = self.expression(constants)
            label = self.answer(
                model.show(model.assigned(initial, PRINTED)))
            members.append(f"static logic [{PRINTED.width - 1}:0]"
                           f" s{index} = {initial.text};")
            self.statements.append(f'$display("{label} %b", s{index});')
        local, local_declaration, constant = self.parameter("L", constants)
        members.append(f"localparam {local_declaration} = {local.text};")
        members.append("bit [$bits(U)-1:0] sized;")
        self.show(constant)
        self.show_decimal("$bits(U)", parameter.width)
        self.show_decimal("$bits(sized)", parameter.width)
        if model.known(parameter.value):
            self.show_decimal(
                "U", model.value_of(parameter.value, parameter.signed))
        for _ in range(4):
            self.show(self.expression(names))
        measured = self.expression(constants)
        self.show_decimal(f"$bits({measured.text})", measured.width)

        inner = self.forwarded(constants)
        constraint, random_type = self.constraint(parameter)
        body = "\n    ".join(self.statements)
        self.text = f"""{inner}
class C #(parameter {declaration} = {default});
  {chr(10).join("  " + member for member in members).strip()}
  rand {random_type} a;
  constraint c {{ {constraint}; }}
  static task go();
    int i = {number};
    {body}
  endtask
endclass
module top;
  C#({actual}) o;
  int ok;
  initial begin
    C#({actual})::go();
    o = new;
    repeat ({CALLS}) begin
      ok = o.randomize(); $display("randomize %0d %h", ok, o.a);
    end
    $finish;
  end
endmodule
"""

    def show_decimal(self, text, value):
        label = self.answer(str(value))
        self.statements.append(f'$display("{label} %0d", {text});')

    def forwarded(self, constants):
        """A class D and the statement that specializes it in C."""
        actual = self.expression(constants)
        while True:
            try:
                model.sized(actual)
                break
            except model.Skip:
                actual = self.expression(constants)
        inner = model.Leaf("W", actual.digits(), actual.signed)
        outer, self.statements = self.statements, []
        self.show(self.expression([inner, inner, model.decimal(3)]))
        self.show_decimal("$bits(W)", inner.width)
        body, self.statements = "\n    ".join(self.statements), outer
        self.statements.append(f"D#({actual.text})::go();")
        return (f"class D #(parameter W = 1);\n  static task go();\n    {body}"
                "\n  endtask\nendclass")

    def constraint(self, parameter):
        """A comparison of the random variable `a`, and its solutions."""
        declared = self.random.choice(RANDOM_TYPES)
        variable = model.Leaf(
            "a", model.bits(0, declared.width), declared.signed)
        while True:
            try:
                comparison = model.Comparison(
                    self.random.choice(["==", "!=", "<", "<=", ">", ">="]),
                    variable, self.expression([parameter, parameter,
                        model.decimal(2)], self.random.choice([0, 1, 1])))
                self.solutions = set()
                for value in range(1 << declared.width):
                    variable.value = model.bits(value, declared.width)
                    state = comparison.digits()[0]
                    if state >= model.X:
                        # An unknown operand is an error (18.3).
                        raise model.Skip
                    if state:
                        self.solutions.add(value)
                return comparison.text[1:-1], declared.text
            except model.Skip:
                if not model.known(parameter.value):
                    self.solutions = set(range(1 << declared.width))
                    return "a == a", declared.text


PRINTED = model.Type("", 140, False, True)


def generate(seed, index, options):
    del options
    design = Specialization(seed, index, False)
    answers = {str(label): answer
               for label, answer in enumerate(design.answers)}
    return design.text + "".join(
        f"// X{label} {answer}\n" for label, answer in answers.items()), (
            answers, design.solutions)


def check(path, expected, output):
    answers, solutions = expected
    printed = dict(re.findall(r"^R(\d+) (\S+)$", output, re.M))
    problems = [f"{path}: R{label} is {printed.get(label, 'not printed')},"
                f" expected {answer}"
                for label, answer in answers.items()
                if printed.get(label) != answer]
    calls = re.findall(r"^randomize (\d+) (\S+)$", output, re.M)
    if len(calls) != CALLS:
        problems.append(f"{path}: {len(calls)} randomize results printed")
    for ok, value in calls:
        if (ok != "0") != bool(solutions):
            problems.append(f"{path}: randomize returned {ok} with"
                            f" {len(solutions)} solutions")
        elif solutions and int(value, 16) not in solutions:
            problems.append(f"{path}: {value} is no solution")
    return problems


if __name__ == "__main__":
    sys.exit(generated_designs.main(
        __doc__, "class_parameters", generate, check))
