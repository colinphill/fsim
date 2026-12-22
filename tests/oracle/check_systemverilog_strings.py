#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generated SystemVerilog string constants with known answers.

Each design computes strings where the language needs constants (IEEE
1800-2023 11.2.1): string parameters, constant functions with string
variables, string methods, $sformatf, comparisons in generate conditions,
overridden parameters and class parameters. A constant function also calls
severity tasks, which report while the design is elaborated (13.4.3). The
answers are computed here from 6.16, 11.4.12.2, 13.4.3, 20.10 and 21.3.3,
never by a simulator.

    check_systemverilog_strings.py --fsim BIN --work DIR --count N --seed S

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

WORDS = ["a", "Ab", "bus", "x_1", "12", "7f", "1_0z", "Zed", "01", "abc", "ABC"]
STATEMENTS = ["append", "prepend", "put", "number", "upper", "loop", "choose"]


def digits_value(text, base):
    """atoi, atohex, atooct and atobin: the leading digits and underscores, as
    an integer of 32 bits (6.16.9, 6.11)."""
    value = 0
    for character in text.lower():
        if character == "_":
            continue
        digit = "0123456789abcdef".find(character)
        if digit < 0 or digit >= base:
            break
        value = value * base + digit
    return (value + 2**31) % 2**32 - 2**31


def substring(text, first, last):
    """substr(first, last) (6.16.8)."""
    if first < 0 or last < first or last >= len(text):
        return ""
    return text[first:last + 1]


class Text:
    """A string expression: its source and its value."""

    def __init__(self, source, value):
        self.source = source
        self.value = value


class Design:
    def __init__(self, seed, index, methods):
        self.methods = methods
        self.random = random_module.Random(seed * 1000003 + index)
        self.answers = []
        self.messages = []
        self.shown = []
        self.build()

    def literal(self):
        word = self.random.choice(WORDS)
        return Text(f'"{word}"', word)

    def text(self, names, depth):
        """A string expression over `names`."""
        random = self.random
        if depth == 0 or random.random() < .2:
            return random.choice(names + [self.literal()])
        kind = random.choice(range(8) if self.methods else [0, 2, 5, 7])
        name = random.choice(names)
        if kind == 0:
            parts = [self.text(names, depth - 1) for _ in range(2)]
            return Text("{" + ", ".join(part.source for part in parts) + "}",
                "".join(part.value for part in parts))
        if kind == 1:
            count = random.randrange(1, 4)
            part = self.text(names, depth - 1)
            return Text(f"{{{count}{{{part.source}}}}}", part.value * count)
        if kind == 2:
            condition, holds = self.condition(names, depth - 1)
            first = self.text(names, depth - 1)
            second = self.text(names, depth - 1)
            # Two literals are packed values of a common width (11.4.11).
            source = (f"string'({first.source})" if self.methods
                      else random.choice(names).source)
            if not self.methods:
                first = next(name for name in names if name.source == source)
            return Text(f"({condition} ? {source} : {second.source})",
                first.value if holds else second.value)
        if kind == 3:
            first, last = random.randrange(-1, 3), random.randrange(0, 5)
            return Text(f"{name.source}.substr({first}, {last})",
                substring(name.value, first, last))
        if kind == 4:
            return random.choice([
                Text(f"{name.source}.toupper()", name.value.upper()),
                Text(f"{name.source}.tolower()", name.value.lower())])
        if kind == 5:
            return self.formatted(names, depth)
        if kind == 6:
            part = self.text(names, depth - 1)
            return Text(f"string'({part.source})", part.value)
        return Text("{" + name.source + ', "."}', name.value + ".")

    def formatted(self, names, depth):
        """$sformatf (21.2.1, 21.3.3)."""
        random = self.random
        value = random.randrange(256)
        part = self.text(names, depth - 1)
        form, shown = random.choice([
            ("%0d", str(value)), ("%h", f"{value:02x}"),
            ("%b", f"{value:08b}"), ("%0h", f"{value:x}"),
            ("%d", f"{value:3d}"), ("%o", f"{value:03o}")])
        return Text(f"$sformatf(\"<%s>{form}%%\", {part.source},"
                    f" 8'd{value})", f"<{part.value}>{shown}%")

    def number(self, names, depth):
        """An int expression over strings, and its value."""
        random = self.random
        if not self.methods:
            condition, holds = self.condition(names, depth)
            return f"({condition} ? 5 : 3)", 5 if holds else 3
        name = random.choice(names)
        kind = random.randrange(7)
        if kind == 0:
            return f"{name.source}.len()", len(name.value)
        if kind == 1:
            position = random.randrange(-1, 4)
            inside = 0 <= position < len(name.value)
            return (f"int'({name.source}.getc({position}))",
                ord(name.value[position]) if inside else 0)
        if kind == 2:
            method, base = random.choice(
                [("atoi", 10), ("atohex", 16), ("atooct", 8), ("atobin", 2)])
            return (f"{name.source}.{method}()",
                digits_value(name.value, base))
        if kind == 3 and name.value:
            position = random.randrange(len(name.value))
            return (f"int'({name.source}[{position}])",
                ord(name.value[position]))
        if kind == 4:
            other = self.text(names, max(depth, 0))
            return (f"int'({name.source}.compare({other.source}) < 0)",
                int(name.value < other.value))
        if kind == 5:
            other = self.text(names, max(depth, 0))
            return (f"int'({name.source}.icompare({other.source}) == 0)",
                int(name.value.lower() == other.value.lower()))
        return f"({name.source}.len() + 3)", len(name.value) + 3

    def condition(self, names, depth):
        """A condition over strings, and whether it holds (6.16)."""
        random = self.random
        name = random.choice(names)
        other = random.choice([name, self.text(names, max(depth, 0))])
        operator = random.choice(["==", "!=", "<", "<=", ">", ">="])
        holds = {"==": name.value == other.value,
                 "!=": name.value != other.value,
                 "<": name.value < other.value,
                 "<=": name.value <= other.value,
                 ">": name.value > other.value,
                 ">=": name.value >= other.value}[operator]
        return f"({name.source} {operator} {other.source})", holds

    def show(self, form, source, value):
        label = f"R{len(self.answers)}"
        self.answers.append(str(value))
        self.shown.append(f'$display("{label} [{form}]", {source});')

    def function(self, name, argument):
        """A constant function of a string, and its value for `argument`."""
        random = self.random
        value = argument
        body = ["string r;", "r = s;"]
        for step in random.sample(STATEMENTS if self.methods
                else ["append", "prepend", "loop"], 3):
            word = self.literal()
            if step == "append":
                body.append(f"r = {{r, {word.source}}};")
                value += word.value
            elif step == "prepend":
                body.append(f"r = {{{word.source}, r}};")
                value = word.value + value
            elif step == "put":
                position = random.randrange(-1, 5)
                body.append(f'r.putc({position}, "q");')
                if 0 <= position < len(value):
                    value = value[:position] + "q" + value[position + 1:]
            elif step == "number":
                number = random.randrange(300)
                method, shown = random.choice([("itoa", str(number)),
                    ("hextoa", f"{number:x}"), ("octtoa", f"{number:o}"),
                    ("bintoa", f"{number:b}")])
                body += ["begin", "  string n;", f"  n.{method}({number});",
                         "  r = {r, n};", "end"]
                value += shown
            elif step == "upper":
                body.append("r = r.toupper();")
                value = value.upper()
            elif step == "loop":
                count = random.randrange(1, 4)
                body += [f"for (int i = 0; i < {count}; i++)",
                         '  r = {r, $sformatf("%0d", i)};']
                value += "".join(str(at) for at in range(count))
            else:
                body += [f"if (r.len() > {len(argument) + 1})",
                         '  r = {r, "L"};', "else", '  r = {r, "S"};']
                value += "L" if len(value) > len(argument) + 1 else "S"
        if random.random() < .4:
            task = random.choice(["$info", "$warning"])
            label = f"M{len(self.messages)}"
            self.messages.append(f"{label} <{value}> 7")
            body.append(f'{task}("{label} <%s> %0d", r, 7);')
        body.append("return r;")
        lines = "\n    ".join(body)
        return (f"  function automatic string {name}(string s);\n"
                f"    {lines}\n  endfunction\n"), value

    def build(self):
        random = self.random
        first = self.literal()
        second = self.text([Text("PA", first.value)], 2)
        names = [Text("PA", first.value), Text("PB", second.value)]
        items = [f"  localparam string PA = {first.source};",
                 f"  localparam string PB = {second.source};"]
        argument = random.choice(names)
        function, value = self.function("f", argument.value)
        items.append(function.rstrip("\n"))
        items.append(f"  localparam string PF = f({argument.source});")
        names.append(Text("PF", value))
        for index in range(3):
            text = self.text(names, 2)
            items.append(f"  localparam string S{index} = {text.source};")
            self.show("%s", f"S{index}", text.value)
            number, value = self.number(names, 1)
            items.append(f"  localparam int N{index} = {number};")
            self.show("%0d", f"N{index}", value)
        self.show("%s", "PF", names[2].value)
        condition, holds = self.condition(names, 1)
        label = len(self.answers)
        self.answers.append("yes" if holds else "no")
        items.append(
            f"  if ({condition}) begin : g initial #1"
            f' $display("R{label} [yes]"); end\n'
            f"  else begin : g initial #1 $display(\"R{label} [no]\"); end")
        override = self.text(names, 1)
        inner = self.text([Text("Q", override.value)], 1)
        label = len(self.answers)
        self.answers += [inner.value, inner.value]
        sub = (f'module sub #(parameter string Q = "d");\n'
               f"  localparam string T = {inner.source};\n"
               f'  initial #1 $display("R{label} [%s]", T);\nendmodule\n'
               f'class holder #(parameter string Q = "d");\n'
               f"  static function void go();\n"
               f'    $display("R{label + 1} [%s]", {inner.source});\n'
               f"  endfunction\nendclass\n")
        items.append(f"  sub #(.Q({override.source})) u();")
        self.shown.append(f"holder#({override.source})::go();")
        shown = "\n    ".join(self.shown)
        body = "\n".join(items)
        self.text_of_design = (f"{sub}module top;\n{body}\n"
            f"  initial begin\n    {shown}\n    #2 $finish;\n  end\n"
            "endmodule\n")


def generate(seed, index, options):
    design = Design(seed, index, not options.without_methods)
    comments = "".join(f"// X{label} [{answer}]\n"
                       for label, answer in enumerate(design.answers))
    comments += "".join(f"// {message}\n" for message in design.messages)
    return design.text_of_design + comments, (design.answers, design.messages)


def check(path, expected, output):
    answers, messages = expected
    printed = dict(re.findall(r"^R(\d+) \[(.*)\]$", output, re.M))
    problems = [f"{path}: R{label} is [{printed.get(str(label), 'missing')}],"
                f" expected [{answer}]"
                for label, answer in enumerate(answers)
                if printed.get(str(label)) != answer]
    problems += [f"{path}: no message `{message}` while it is elaborated"
                 for message in messages if message not in output]
    return problems


def arguments(parser):
    parser.add_argument("--without-methods", action="store_true",
        help="use no string methods and no casts")


if __name__ == "__main__":
    sys.exit(generated_designs.main(
        __doc__, "strings", generate, check, arguments))
