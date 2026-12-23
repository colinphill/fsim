#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generated SystemVerilog expressions over every kind of operand.

An operand has the width, sign and states of its declared type wherever the
object is (IEEE 1800-2023 6.8, 7.2, 8.5, 23.6): a variable, a member of a
structure, a class property, an element, a result, a hierarchical name. The
expression then follows 11.6 and 11.8. Each design prints expressions over
such operands; systemverilog_constant_model.py says what they must be.

    check_systemverilog_operands.py --fsim BIN --work DIR --count N --seed S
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
WRITTEN = [
    model.Type("int", 32, True, False),
    model.Type("byte", 8, True, False),
    model.Type("shortint", 16, True, False),
    model.Type("longint", 64, True, False),
    model.Type("integer", 32, True, True),
    model.Type("int unsigned", 32, False, False),
    model.Type("byte unsigned", 8, False, False),
    model.Type("logic signed [6:0]", 7, True, True),
    model.Type("logic [11:0]", 12, False, True),
    model.Type("bit signed [2:0]", 3, True, False),
    model.Type("bit [39:0]", 40, False, False),
    model.Type("logic signed [69:0]", 70, True, True),
]


class Design:
    """One design: its text and the answers its R lines must print."""

    def __init__(self, seed, index):
        self.random = random_module.Random(seed * 1000003 + index)
        self.four_state = self.random.random() < .25
        self.answers = []
        self.leaves = []
        self.typedefs = ""
        self.named = []
        for number, written in enumerate(
                self.random.sample(WRITTEN, 4)):
            self.typedefs += f"typedef {written.text} t{number};\n"
            self.named.append(model.Type(f"t{number}", written.width,
                written.signed, written.four_state))
        self.build()

    def type(self):
        """A type, written out or named by a typedef."""
        return self.random.choice(
            self.named if self.random.random() < .5 else WRITTEN)

    def value(self, target):
        """A value of the type, and a literal for it."""
        random = self.random
        width = target.width
        number = random.choice([random.getrandbits(width), (1 << width) - 4,
            (1 << width) - 1, 5, random.getrandbits(width)])
        digits = model.bits(number, width)
        if self.four_state and target.four_state and random.random() < .4:
            digits[random.randrange(width)] = random.choice([model.X, model.Z])
        return digits, f"{width}'b{model.show(digits)}"

    def operand(self, text, target):
        """An operand read as `text`; returns the literal to store in it."""
        digits, literal = self.value(target)
        self.leaves.append(model.Leaf(text, digits, target.signed))
        return literal

    def expression(self, leaves):
        for _ in range(2000):
            try:
                expression = model.random_expression(self.random, leaves,
                    self.random.choice([1, 1, 2, 2, 3]), self.four_state)
                if (expression.width > 130 or isinstance(expression,
                        (model.Fill, model.Leaf))
                        or not any(leaf.text in expression.text
                                   for leaf in leaves)):
                    continue
                expression.digits()
                model.assigned(expression, PRINTED)
                return expression
            except model.Skip:
                continue
        raise RuntimeError("no expression with a fixed value")

    def answer(self, text):
        self.answers.append(text)
        return f"R{len(self.answers) - 1}"

    def show(self, leaves):
        """A statement that uses an expression, and what it prints."""
        random = self.random
        expression = self.expression(leaves)
        digits = expression.digits()
        kind = random.random()
        if kind < .2 and model.known(digits):
            label = self.answer(str(model.value_of(digits, expression.signed)))
            return f'$display("{label} %0d", {expression.text});'
        if kind < .35:
            label = self.answer(str(int(model.truth(digits) == 1)))
            return (f'if ({expression.text}) $display("{label} 1");'
                    f' else $display("{label} 0");')
        if kind < .5:
            target = random.choice(WRITTEN)
            label = self.answer(model.show(model.assigned(expression, target)))
            return (f"begin automatic {target.text} r_ = {expression.text};"
                    f' $display("{label} %b", r_); end')
        label = self.answer(model.show(model.assigned(expression, PRINTED)))
        return (f"begin logic [{PRINTED.width - 1}:0] r_;"
                f" r_ = {expression.text};"
                f' $display("{label} %b", r_); end')

    def build(self):
        types = [self.type() for _ in range(18)]
        (ua, ub, pa, pb, prop, stat, constant, plain, element, result, method,
         generic, member, parameter, interface, formal, local, fixed) = types
        store = []

        def keep(target, declared, read=None):
            store.append(
                f"{target} = {self.operand(read or target, declared)};")

        def initial(text, declared):
            return self.operand(text, declared)

        keep("v", plain)
        keep("u.a", ua)
        keep("u.b", ub)
        keep("u.n.b", pb)
        keep("p.a", pa)
        keep("p.b", pb)
        keep("us[1].a", ua)
        keep("c.p", prop)
        keep("C::s", stat)
        keep("c.u.a", ua)
        keep("c.k.b", pb)
        keep("c.d.p", prop)
        keep("g.p", generic)
        keep("q[0]", element)
        keep("w[\"a\"]", element)
        keep("m[1][0]", element)
        keep("sub.k", member)
        keep("i.v", interface)
        store.append(f"us[0].b = {self.operand('uq[0].b', ub)};")
        store.append("uq.push_back(us[0]);")
        constants = [initial("C::K", constant), initial("sub.P", parameter),
                     initial("F", fixed), initial("f()", result),
                     initial("c.m()", method)]
        # A parameter without a type has the type of its value (6.20.2).
        untyped = model.random_literal(self.random, False)
        while isinstance(untyped, model.Fill):
            untyped = model.random_literal(self.random, False)
        self.leaves.append(
            model.Leaf("U", untyped.digits(), untyped.signed))

        # Inside a method the class's own properties are the operands.
        inside = [model.Leaf(leaf.text.replace("c.", self.random.choice(
                      ["", "this."])).replace("C::", ""), leaf.value,
                      leaf.signed)
                  for leaf in self.leaves
                  if leaf.text in ("c.p", "C::s", "c.u.a", "c.k.b", "c.d.p",
                                   "C::K", "c.m()")]
        actual, literal = self.value(formal)
        inside.append(model.Leaf("x", actual, formal.signed))
        methods = [self.show(inside) for _ in range(5)]
        automatic, start = self.value(local)
        self.leaves.append(model.Leaf("l", automatic, local.signed))
        shown = [self.show(self.leaves) for _ in range(9)]
        # Few operands, each used often.
        few = self.random.sample(self.leaves, 3)
        shown += [self.show(few) for _ in range(9)]
        self.text = (
            f"{self.typedefs}"
            f"typedef struct packed {{ {pa.text} a; {pb.text} b; }} ps_t;\n"
            f"typedef struct {{ {ua.text} a; {ub.text} b; ps_t n; }} us_t;\n"
            f"interface ifc; {interface.text} v; endinterface\n"
            f"module leaf #(parameter {parameter.text} P = {constants[1]});"
            f" {member.text} k; endmodule\n"
            f"class D; {prop.text} p; endclass\n"
            f"class G #(type T = int); T p; endclass\n"
            f"class C;\n  {prop.text} p; static {stat.text} s; us_t u;"
            f" ps_t k; D d;\n  localparam {constant.text} K = {constants[0]};\n"
            f"  function new; d = new; endfunction\n"
            f"  function {method.text} m(); return {constants[4]};"
            f" endfunction\n"
            f"  function void t({formal.text} x);\n    "
            + "\n    ".join(methods)
            + "\n  endfunction\nendclass\n"
            f"module top;\n  {plain.text} v; us_t u; ps_t p; us_t us[2];"
            f" us_t uq[$]; C c; G#({generic.text}) g;\n"
            f"  {element.text} q[$]; {element.text} w[string];"
            f" {element.text} m[2][2];\n  leaf sub(); ifc i();\n"
            f"  localparam U = {untyped.text};"
            f" localparam {fixed.text} F = {constants[2]};\n"
            f"  function automatic {result.text} f(); return {constants[3]};"
            f" endfunction\n"
            f"  initial begin\n    automatic {local.text} l = {start};\n"
            f"    c = new; g = new; q.push_back(0);\n    "
            + "\n    ".join(store) + "\n    #1;\n    "
            + "\n    ".join(shown)
            + f"\n    c.t({literal});\n  end\nendmodule\n")


def generate(seed, index, _options):
    design = Design(seed, index)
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


if __name__ == "__main__":
    sys.exit(generated_designs.main(__doc__, "operands", generate, check))
