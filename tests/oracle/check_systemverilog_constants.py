#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generated SystemVerilog constants with independently computed answers.

Each design declares a package, a module with parameters and localparams, and
generates; it prints the constants, and systemverilog_constant_model.py says
what they must be. The checked set is fixed by its seed:

    check_systemverilog_constants.py --fsim BIN --work DIR --count N --seed S

`--write DIR` writes the designs instead, with their answers in comments.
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

PRINTED = model.Type("", 140, False, True)
FEATURES = ["function", "generate_if", "generate_case", "generate_for",
            "range", "replication", "structure", "index", "type_parameter",
            "case"]
ENUMERATION_BASES = [
    model.Type("int", 32, True, False),
    model.Type("logic [7:0]", 8, False, True),
    model.Type("byte", 8, True, False),
    model.Type("bit [39:0]", 40, False, False),
    model.Type("logic signed [4:0]", 5, True, True),
]


class Design:
    """One design: its text and the answers its R lines must print."""

    def __init__(self, seed, index, plain_enumeration):
        self.random = random_module.Random(seed * 1000003 + index)
        self.four_state = self.random.random() < .4
        self.answers = []
        self.items = []
        self.statements = []
        self.build(plain_enumeration)

    def expression(self, leaves, depth=None, widest=130):
        """An expression whose value the standard fixes."""
        for _ in range(2000):
            try:
                expression = model.random_expression(self.random, leaves,
                    self.random.choice([1, 2, 2, 3])
                    if depth is None else depth, self.four_state)
                if expression.width > widest:
                    continue
                expression.digits()
                expression.evaluate(PRINTED.width, expression.signed)
                model.assigned(expression, PRINTED)
                return expression
            except model.Skip:
                continue
        raise RuntimeError("no expression with a fixed value")

    def declared(self, name, expression, form=None):
        """The declaration of a parameter with `expression` as its value, and
        the constant it then is (6.20.2)."""
        if form is None:
            form = self.random.choice(["untyped", "untyped", "typed", "typed",
                                       "signed", "unsigned"])
        if form == "typed":
            target = self.random.choice(model.PARAMETER_TYPES)
            return f"{target.text} {name}", model.Leaf(name,
                model.assigned(expression, target), target.signed,
                model.X if target.four_state else 0)
        if form == "untyped":
            model.sized(expression)
            return name, model.Leaf(
                name, expression.digits(), expression.signed)
        return f"{form} {name}", model.Leaf(
            name, expression.digits(), form == "signed")

    def parameter(self, name, leaves):
        while True:
            expression = self.expression(leaves)
            try:
                return (expression, *self.declared(name, expression))
            except model.Skip:
                continue

    def answer(self, text):
        self.answers.append(text)
        return f"R{len(self.answers) - 1}"

    def show(self, expression):
        """A statement printing the expression assigned to 140 bits."""
        label = self.answer(model.show(model.assigned(expression, PRINTED)))
        self.statements.append(
            f"begin logic [{PRINTED.width - 1}:0] r_; r_ = {expression.text};"
            f' $display("{label} %b", r_); end')

    def build(self, plain_enumeration):
        random = self.random
        initial, declaration, constant = self.parameter(
            "K", [model.decimal(3)])
        package = (f"package p;\n  parameter {declaration}"
                   f" = {initial.text};\n")
        leaves = [model.Leaf("p::K", constant.value, constant.signed)]
        package += self.enumeration(constant, leaves, plain_enumeration)
        package += "endpackage\n"

        # U is overridden or keeps its default; V depends on U.
        u_value = self.expression(leaves)
        form = random.choice(
            ["untyped", "untyped", "typed", "signed", "unsigned"])
        while form == "untyped" and isinstance(u_value, model.Fill):
            u_value = self.expression(leaves)
        u_declaration, self.u = self.declared("U", u_value, form)
        override = random.choice(["name", "position", "default", "defparam"])
        v_value, v_declaration, self.v = self.parameter(
            "V", [self.u, self.u, leaves[0]])
        l_value, l_declaration, self.l = self.parameter(
            "L", [self.u, self.v, self.v] + leaves)
        for name in (self.u, self.v, self.l):
            self.show(name)
        # Constants as the operands of an expression in a procedure.
        self.show(self.expression([self.u, self.v, self.l] + leaves))

        features = random.sample(FEATURES, 4)
        for feature in features:
            getattr(self, feature)()

        default = u_value.text if override == "default" else "1"
        instance = {
            "name": f"m #(.U({u_value.text})) i();",
            "position": f"m #({u_value.text}) i();",
            "default": "m i();",
            "defparam": f"m i(); defparam i.U = {u_value.text};",
        }[override]
        self.text = (
            f"// {override} {' '.join(features)}\n{package}"
            f"module m #(parameter {u_declaration} = {default},"
            f" parameter {v_declaration} = {v_value.text});\n"
            f"  localparam {l_declaration} = {l_value.text};\n"
            f"{''.join(self.items)}  initial begin\n    "
            + "\n    ".join(self.statements)
            + f"\n  end\nendmodule\nmodule top;\n  {instance}\n"
            "  initial #1 $finish;\nendmodule\n")

    def enumeration(self, constant, leaves, plain):
        """An enumeration whose literals have its base type (6.19)."""
        base = self.random.choice(ENUMERATION_BASES)
        first = None
        for _ in range(50):
            value = self.expression([constant])
            candidate = model.type_cast(
                model.Type("b_t", base.width, base.signed, base.four_state),
                value)
            digits = candidate.digits()
            # The next literal is one more, which must fit.
            highest = [1] * (base.width - 1)
            if (model.known(digits) and digits != highest + [1]
                    and not (base.signed and digits[:-1] == highest)):
                first = candidate
                break
        if plain and self.random.random() < .5:
            value = self.random.randrange(0, 8)
            first = model.Leaf(
                str(value), model.bits(value, base.width), base.signed)
        if first is None:
            return ""
        digits = first.digits()
        following = model.bits(model.unsigned_value(digits) + 1, base.width)
        leaves += [model.Leaf("p::EA", digits, base.signed),
                   model.Leaf("p::EB", following, base.signed)]
        return (f"  typedef {base.text} b_t;\n  typedef enum {base.text}"
                f" {{EA = {first.text}, EB}} e_t;\n")

    def function(self):
        """A constant function call (13.4.3)."""
        first_type, second_type, result_type = [
            self.random.choice(model.PARAMETER_TYPES) for _ in range(3)]
        first = self.expression([self.u, self.v])
        second = self.expression([self.l, self.v])
        formals = [
            model.Leaf("a", model.assigned(first, first_type),
                       first_type.signed),
            model.Leaf("b", model.assigned(second, second_type),
                       second_type.signed)]
        result = self.expression(formals)
        self.items.append(
            f"  function automatic {result_type.text} f("
            f"input {first_type.text} a, input {second_type.text} b);"
            f" return {result.text}; endfunction\n"
            f"  localparam F = f({first.text}, {second.text});\n")
        self.show(model.Leaf(
            "F", model.assigned(result, result_type), result_type.signed))

    def generate_if(self):
        """An unknown condition selects the else branch (27.5, 12.4)."""
        condition = self.expression([self.u, self.v, self.l])
        label = self.answer(str(int(model.truth(condition.digits()) == 1)))
        self.items.append(
            f"  if ({condition.text}) begin : gi initial"
            f' $display("{label} 1"); end else begin : gj initial'
            f' $display("{label} 0"); end\n')

    def generate_case(self):
        """The first item equal in the common type is selected (27.5, 12.5)."""
        selector = self.expression([self.u, self.v])
        items = [self.expression([self.u, self.l], 1),
                 self.expression([self.v], 1)]
        width = max(selector.width, *(item.width for item in items))
        signed = selector.signed and all(item.signed for item in items)
        value = selector.evaluate(width, signed)
        matches = [item.evaluate(width, signed) == value for item in items]
        label = self.answer(str(matches.index(True) if any(matches) else 2))
        self.items.append(
            f"  case ({selector.text})"
            f' {items[0].text}: initial $display("{label} 0");'
            f' {items[1].text}: initial $display("{label} 1");'
            f' default: initial $display("{label} 2"); endcase\n')

    def generate_for(self):
        """A localparam of each iteration and its expression in a process."""
        genvar = model.Leaf("g", model.integer(0), True)
        for _ in range(200):
            expression = self.expression([genvar, genvar, self.u])
            answers = []
            try:
                for value in range(3):
                    genvar.value = model.integer(value)
                    answers.append(
                        model.show(model.assigned(expression, PRINTED)))
                break
            except model.Skip:
                continue
        else:
            return
        first = len(self.answers)
        self.answers.extend(answers)
        self.items.append(
            "  for (genvar g = 0; g < 3; g++) begin : gf"
            f" localparam T = {expression.text};"
            f" logic [{PRINTED.width - 1}:0] r_;"
            f" initial begin r_ = {expression.text};"
            f' $display("R%0d %b", {first} + g, r_); end end\n')

    def range(self):
        bound = model.size_cast(self.random.choice([3, 5, 6]),
            self.expression([self.u, self.v, self.l]))
        digits = bound.digits()
        if not model.known(digits):
            return
        label = self.answer(
            str(abs(model.value_of(digits, bound.signed)) + 1))
        self.items.append(f"  logic [{bound.text}:0] vr;"
                          f' initial $display("{label} %0d", $bits(vr));\n')

    def replication(self):
        count = model.size_cast(
            4, model.as_unsigned(self.expression([self.u, self.v])))
        digits = count.digits()
        if not model.known(digits) or 1 not in digits:
            return
        times = model.unsigned_value(digits)
        operand = self.expression([self.l, self.v], 1, 20)
        if (isinstance(operand, model.Fill)
                or times * operand.width > PRINTED.width):
            return
        self.show(model.Primary(
            f"{{{count.text}{{{operand.text}}}}}", times * operand.width,
            False, lambda: operand.digits() * times))

    def structure(self):
        """The members of a keyed assignment pattern (10.9.2)."""
        # A member needs a type of its own, not only a sign or a range.
        types = [self.random.choice(model.PARAMETER_TYPES) for _ in range(2)]
        named = [t for t in types if t.text[0] != "["
                 and not t.text.startswith("signed")]
        if not named:
            return
        first_type, second_type = named[0], named[-1]
        first = self.expression([self.u, self.v])
        second = self.expression([self.l])
        a = model.assigned(first, first_type)
        b = model.assigned(second, second_type)
        self.items.append(
            f"  typedef struct packed {{ {first_type.text} a;"
            f" {second_type.text} b; }} s_t;\n"
            f"  localparam s_t S = '{{a: {first.text}, b: {second.text}}};\n")
        self.show(model.Leaf("S", b + a, False))
        self.show(self.expression([model.Leaf("S.a", a, first_type.signed),
            model.Leaf("S.b", b, second_type.signed), self.u]))

    def index(self):
        """A select outside the constant is x, or 0 for two states (11.5.1)."""
        constant = self.random.choice([self.u, self.v, self.l])
        index = self.expression([self.u, self.v])
        if constant.width < 2 or isinstance(index, model.Fill):
            return
        digits = index.digits()
        position = (model.value_of(digits, index.signed)
                    if model.known(digits) else None)
        if position is not None and 0 <= position < constant.width:
            digit = constant.value[position]
        else:
            digit = constant.outside
        if digit is not None:
            self.show(model.Primary(f"{constant.text}[{index.text}]", 1,
                False, lambda: [digit]))

    def type_parameter(self):
        target = self.random.choice(model.CAST_TYPES)
        value = self.expression([self.u, self.v])
        self.items.append(f"  localparam type T_ = {target.text};\n"
                          f"  localparam T_ Q = {value.text};\n")
        self.show(self.expression([model.Leaf(
            "Q", model.assigned(value, target), target.signed), self.u]))

    def case(self):
        """A case statement compares in the common type (12.5)."""
        selector = self.expression([self.u, self.v])
        item = self.expression([self.l, self.v], 1)
        width = max(selector.width, item.width)
        signed = selector.signed and item.signed
        label = self.answer(str(int(selector.evaluate(width, signed)
                                    == item.evaluate(width, signed))))
        self.statements.append(
            f"case ({selector.text}) {item.text}:"
            f' $display("{label} 1"); default: $display("{label} 0"); endcase')


def generate(seed, index, options):
    design = Design(seed, index, options.plain_enumeration)
    answers = {str(label): answer
               for label, answer in enumerate(design.answers)}
    return design.text + "".join(
        f"// X{label} {answer}\n" for label, answer in answers.items()), answers


def check(path, answers, output):
    printed = dict(re.findall(r"^R(\d+) (\S+)$", output, re.M))
    return [f"{path}: R{label} is {printed.get(label, 'not printed')},"
            f" expected {answer}"
            for label, answer in answers.items()
            if printed.get(label) != answer]


def add_arguments(parser):
    parser.add_argument("--plain-enumeration", action="store_true",
        help="give half of the enumerations an unsized first literal")


if __name__ == "__main__":
    sys.exit(generated_designs.main(
        __doc__, "constants", generate, check, add_arguments))
