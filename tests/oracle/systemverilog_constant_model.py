# SPDX-License-Identifier: Apache-2.0
"""A four-state model of SystemVerilog constant expressions.

Written from IEEE 1800-2023 (5.7.1, 6.19, 6.20, 6.24.1, 10.7, 11.4 to 11.8)
alone: it never asks a simulator, so it can check one. A value is a list of
digits, the least significant first: 0, 1, X or Z.
"""

X = 2
Z = 3


class Skip(Exception):
    """The standard leaves the result open, or the design would be illegal."""


class Type:
    """An integral type: its text, width, sign and whether it holds x and z."""

    def __init__(self, text, width, signed, four_state):
        self.text = text
        self.width = width
        self.signed = signed
        self.four_state = four_state


CAST_TYPES = [
    Type("int", 32, True, False),
    Type("byte", 8, True, False),
    Type("longint", 64, True, False),
    Type("integer", 32, True, True),
]
PARAMETER_TYPES = CAST_TYPES + [
    Type("bit [5:0]", 6, False, False),
    Type("logic signed [11:0]", 12, True, True),
    Type("logic [76:0]", 77, False, True),
    Type("int unsigned", 32, False, False),
    Type("signed [6:0]", 7, True, True),
    Type("[9:0]", 10, False, True),
    Type("shortint", 16, True, False),
    Type("byte unsigned", 8, False, False),
    Type("logic [3:0]", 4, False, True),
]


def bits(value, width):
    return [(value >> position) & 1 for position in range(width)]


def known(digits):
    return all(digit < X for digit in digits)


def unsigned_value(digits):
    return sum(digit << position for position, digit in enumerate(digits))


def value_of(digits, signed):
    value = unsigned_value(digits)
    return value - (1 << len(digits)) if signed and digits[-1] else value


def extend(digits, width, signed):
    if width <= len(digits):
        return digits[:width]
    return digits + [digits[-1] if signed else 0] * (width - len(digits))


def show(digits):
    return "".join("01xz"[digit] for digit in reversed(digits))


def truth(digits):
    """1, 0, or X for a value that is not known to be nonzero (12.4)."""
    if 1 in digits:
        return 1
    return 0 if known(digits) else X


class Expression:
    """An expression with its text, self-determined width and sign."""

    def __init__(self, text, width, signed):
        self.text = text
        self.width = width
        self.signed = bool(signed)

    def evaluate(self, width, signed):
        """The digits in a context of `width` bits and `signed` (11.6, 11.8)."""
        raise NotImplementedError

    def digits(self):
        """The self-determined value."""
        return self.evaluate(self.width, self.signed)


class Leaf(Expression):
    """A literal or the name of a constant."""

    def __init__(self, text, value, signed, outside=None):
        super().__init__(text, len(value), signed)
        self.value = value
        # What a select outside the constant reads (11.5.1), where known.
        self.outside = outside

    def evaluate(self, width, signed):
        return extend(self.value, width, signed)


class Fill(Expression):
    """'0, '1, 'x or 'z: every bit of its context (5.7.1)."""

    def __init__(self, digit):
        super().__init__("'" + "01xz"[digit], 1, False)
        self.digit = digit

    def evaluate(self, width, signed):
        return [self.digit] * width


class Unary(Expression):
    def __init__(self, operator, operand):
        super().__init__(
            f"({operator}{operand.text})", operand.width, operand.signed)
        self.operator = operator
        self.operand = operand

    def evaluate(self, width, signed):
        digits = self.operand.evaluate(width, signed)
        if self.operator == "~":
            return [1 - digit if digit < X else X for digit in digits]
        if not known(digits):
            return [X] * width
        return bits(-unsigned_value(digits), width)


class Reduction(Expression):
    """&, |, ^ and !, of a self-determined operand (11.4.7, 11.4.9)."""

    def __init__(self, operator, operand):
        super().__init__(f"({operator}{operand.text})", 1, False)
        self.operator = operator
        self.operand = operand

    def evaluate(self, width, signed):
        digits = self.operand.digits()
        if self.operator == "!":
            holds = truth(digits)
            result = X if holds == X else 1 - holds
        elif self.operator == "&":
            result = 0 if 0 in digits else 1 if known(digits) else X
        elif self.operator == "|":
            result = truth(digits)
        else:
            result = sum(digits) & 1 if known(digits) else X
        return extend([result], width, False)


class Binary(Expression):
    """An operator whose operands take the context's width and sign."""

    def __init__(self, operator, left, right):
        super().__init__(f"({left.text} {operator} {right.text})",
            max(left.width, right.width), left.signed and right.signed)
        self.operator = operator
        self.left = left
        self.right = right

    def evaluate(self, width, signed):
        left = self.left.evaluate(width, signed)
        right = self.right.evaluate(width, signed)
        pairs = list(zip(left, right))
        if self.operator == "&":
            return [0 if 0 in pair else 1 if pair == (1, 1) else X
                    for pair in pairs]
        if self.operator == "|":
            return [1 if 1 in pair else 0 if pair == (0, 0) else X
                    for pair in pairs]
        if self.operator == "^":
            return [a ^ b if a < X and b < X else X for a, b in pairs]
        if not known(left) or not known(right):
            return [X] * width
        a = value_of(left, signed)
        b = value_of(right, signed)
        if self.operator in "/%":
            if b == 0:
                return [X] * width
            # The quotient is truncated toward zero, and the remainder has
            # the sign of the first operand (11.4.3).
            quotient = abs(a) // abs(b)
            if (a < 0) != (b < 0):
                quotient = -quotient
            return bits(quotient if self.operator == "/"
                        else a - quotient * b, width)
        return bits({"+": a + b, "-": a - b, "*": a * b}[self.operator], width)


class Shift(Expression):
    """The right operand is self-determined and unsigned (11.4.10)."""

    def __init__(self, operator, left, right):
        super().__init__(f"({left.text} {operator} {right.text})",
            left.width, left.signed)
        self.operator = operator
        self.left = left
        self.right = right

    def evaluate(self, width, signed):
        digits = self.left.evaluate(width, signed)
        count = self.right.digits()
        if not known(count):
            return [X] * width
        count = min(unsigned_value(count), width)
        if self.operator in ("<<", "<<<"):
            return ([0] * count + digits)[:width]
        fill = digits[-1] if self.operator == ">>>" and signed else 0
        return digits[count:] + [fill] * count


class Power(Expression):
    """The right operand is self-determined (11.4.3, Table 11-4)."""

    def __init__(self, left, right):
        super().__init__(f"({left.text} ** {right.text})",
            left.width, left.signed)
        self.left = left
        self.right = right

    def evaluate(self, width, signed):
        digits = self.left.evaluate(width, signed)
        power = self.right.digits()
        if not known(digits) or not known(power):
            return [X] * width
        base = value_of(digits, signed)
        exponent = value_of(power, self.right.signed)
        if exponent < 0:
            if base == 0:
                return [X] * width
            result = 0 if abs(base) > 1 else base if exponent % 2 else 1
            return bits(result, width)
        return bits(pow(base, exponent, 1 << width), width)


class Comparison(Expression):
    """The operands are sized to each other, not to the context (11.6.1)."""

    def __init__(self, operator, left, right):
        super().__init__(f"({left.text} {operator} {right.text})", 1, False)
        self.operator = operator
        self.left = left
        self.right = right

    def evaluate(self, width, signed):
        common = max(self.left.width, self.right.width)
        both_signed = self.left.signed and self.right.signed
        left = self.left.evaluate(common, both_signed)
        right = self.right.evaluate(common, both_signed)
        if self.operator in ("==?", "!=?"):
            # An x or z bit of the right operand matches any bit (11.4.6).
            compared = [(a, b) for a, b in zip(left, right) if b < X]
            differs = any(a < X and a != b for a, b in compared)
            if any(a >= X for a, _ in compared):
                if differs:
                    raise Skip
                result = X
            else:
                result = int(differs == (self.operator == "!=?"))
        elif self.operator in ("===", "!=="):
            result = int((left == right) == (self.operator == "==="))
        elif not known(left) or not known(right):
            # Whether differing known bits decide == is left open (11.4.5).
            if self.operator in ("==", "!=") and any(
                    a < X and b < X and a != b for a, b in zip(left, right)):
                raise Skip
            result = X
        else:
            a = value_of(left, both_signed)
            b = value_of(right, both_signed)
            result = int({"<": a < b, "<=": a <= b, ">": a > b, ">=": a >= b,
                          "==": a == b, "!=": a != b}[self.operator])
        return extend([result], width, False)


class Logical(Expression):
    """&&, ||, -> and <-> (11.4.7)."""

    def __init__(self, operator, left, right):
        super().__init__(f"({left.text} {operator} {right.text})", 1, False)
        self.operator = operator
        self.left = left
        self.right = right

    def evaluate(self, width, signed):
        operands = truth(self.left.digits()), truth(self.right.digits())
        if self.operator == "<->":
            result = X if X in operands else int(operands[0] == operands[1])
            return extend([result], width, False)
        if self.operator == "->":
            operands = {0: 1, 1: 0, X: X}[operands[0]], operands[1]
        decisive = 0 if self.operator == "&&" else 1
        if decisive in operands:
            result = decisive
        else:
            result = X if X in operands else 1 - decisive
        return extend([result], width, False)


class Conditional(Expression):
    """An unknown condition merges the two values bit by bit (11.4.11)."""

    def __init__(self, condition, first, second):
        super().__init__(
            f"({condition.text} ? {first.text} : {second.text})",
            max(first.width, second.width), first.signed and second.signed)
        self.condition = condition
        self.first = first
        self.second = second

    def evaluate(self, width, signed):
        holds = truth(self.condition.digits())
        if holds < X:
            return (self.first if holds else self.second).evaluate(
                width, signed)
        return [a if a == b and a < X else X
                for a, b in zip(self.first.evaluate(width, signed),
                                self.second.evaluate(width, signed))]


class Primary(Expression):
    """A concatenation, cast, call or select: a value of its own type."""

    def __init__(self, text, width, signed, compute):
        super().__init__(text, width, signed)
        self.compute = compute

    def evaluate(self, width, signed):
        digits = self.compute()
        assert len(digits) == self.width, (self.text, len(digits), self.width)
        return extend(digits, width, signed)


def sized(expression):
    if isinstance(expression, Fill):
        raise Skip
    return expression


def concatenation(*parts):
    for part in parts:
        sized(part)
    return Primary("{" + ", ".join(part.text for part in parts) + "}",
        sum(part.width for part in parts), False,
        lambda: [digit for part in reversed(parts) for digit in part.digits()])


def replication(count, operand):
    sized(operand)
    return Primary(f"{{{count}{{{operand.text}}}}}", count * operand.width,
        False, lambda: operand.digits() * count)


def as_signed(operand):
    return Primary(
        f"$signed({operand.text})", operand.width, True, operand.digits)


def as_unsigned(operand):
    return Primary(
        f"$unsigned({operand.text})", operand.width, False, operand.digits)


def assigned(expression, target):
    """The digits a target takes: the expression is evaluated at the wider of
    both widths with its own sign, then cut (10.7)."""
    digits = expression.evaluate(
        max(target.width, expression.width), expression.signed)
    return [digit if digit < X or target.four_state else 0
            for digit in digits[:target.width]]


def type_cast(target, operand):
    return Primary(f"{target.text}'({operand.text})", target.width,
        target.signed, lambda: assigned(operand, target))


def size_cast(width, operand):
    return Primary(f"{width}'({operand.text})", width, operand.signed,
        lambda: operand.evaluate(
            max(width, operand.width), operand.signed)[:width])


def integer(value):
    return bits(value, 32)


def bit_count(operand):
    sized(operand)
    return Primary(f"$bits({operand.text})", 32, True,
        lambda: integer(operand.width))


def ceiling_log2(operand):
    def compute():
        digits = operand.digits()
        if not known(digits):
            raise Skip
        value = unsigned_value(digits)
        return integer(0 if value <= 1 else (value - 1).bit_length())
    return Primary(f"$clog2({operand.text})", 32, True, compute)


def count_ones(operand):
    return Primary(f"$countones({operand.text})", 32, True,
        lambda: integer(operand.digits().count(1)))


def is_unknown(operand):
    return Primary(f"$isunknown({operand.text})", 1, False,
        lambda: [int(not known(operand.digits()))])


def part_select(operand, high, low):
    text = f"{high}:{low}" if high != low else f"{high}"
    return Primary(f"{operand.text}[{text}]", high - low + 1, False,
        lambda: operand.digits()[low:high + 1])


def decimal(value):
    if value >= 0:
        return Leaf(str(value), integer(value), True)
    return Unary("-", Leaf(str(-value), integer(-value), True))


def based_literal(digits, signed):
    sign = "s" if signed else ""
    if known(digits) and len(digits) > 4:
        text = f"{len(digits)}'{sign}h{unsigned_value(digits):x}"
    else:
        text = f"{len(digits)}'{sign}b{show(digits)}"
    return Leaf(text, digits, signed)


def random_literal(random, four_state):
    kind = random.random()
    if kind < .3:
        return decimal(random.choice([0, 1, 2, 3, 7, 100, -1, -5, 2147483647]))
    if kind < .36:
        return Fill(random.choice([0, 1, 1, X if four_state else 1]))
    width = random.choice([1, 2, 3, 4, 5, 8, 16, 31, 32, 33, 40, 64, 65, 100])
    value = random.choice([random.getrandbits(width), (1 << width) - 1,
        1 << (width - 1), 1, random.getrandbits(width) & 15])
    digits = bits(value, width)
    if four_state and random.random() < .3:
        for _ in range(random.choice([1, 1, 3])):
            digits[random.randrange(width)] = random.choice([X, X, Z])
    return based_literal(digits, random.random() < .5)


def random_expression(random, leaves, depth, four_state):
    """An expression over `leaves` with at most `depth` nested operators."""
    if depth == 0 or random.random() < .15:
        if random.random() < .75:
            return random.choice(leaves)
        return random_literal(random, four_state)

    def operand():
        return random_expression(random, leaves, depth - 1, four_state)

    kind = random.randrange(22)
    if kind < 2:
        return Unary(random.choice("~-"), operand())
    if kind < 8:
        return Binary(random.choice("+-*/%&|^+-"), operand(), operand())
    if kind < 10 and random.random() < .2:
        return Power(operand(), operand())
    if kind < 10:
        return Shift(random.choice(["<<", ">>", ">>>", "<<<"]), operand(),
            random.choice([decimal(1), decimal(3),
                based_literal(bits(5, 3), True),
                based_literal(bits(9, 4), False), decimal(-1)]))
    if kind < 12:
        return Comparison(random.choice(
            ["<", "<=", ">", ">=", "==", "!=", "===", "!==", "==?", "!=?"]),
            operand(), operand())
    if kind < 13:
        return Logical(random.choice(["&&", "||", "->", "<->"]),
            operand(), operand())
    if kind < 14:
        return Conditional(operand(), operand(), operand())
    if kind < 15:
        return Reduction(random.choice("&|^!"), operand())
    if kind < 16:
        return concatenation(operand(), operand())
    if kind < 17:
        return random.choice(
            [bit_count, ceiling_log2, count_ones, is_unknown])(operand())
    if kind < 18:
        return random.choice([as_signed, as_unsigned])(operand())
    if kind < 19:
        return type_cast(random.choice(CAST_TYPES), operand())
    if kind < 20:
        return size_cast(random.choice([3, 8, 20, 40, 70]), operand())
    if kind < 21:
        return replication(2, operand())
    names = [leaf for leaf in leaves if leaf.text.isidentifier()]
    if not names:
        return operand()
    name = random.choice(names)
    high = random.randrange(name.width)
    return part_select(name, high, random.randrange(high + 1))
