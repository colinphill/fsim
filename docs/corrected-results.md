<!-- SPDX-License-Identifier: Apache-2.0 -->
# Results to recheck

This page lists faults that made fsim give a wrong result without a message.
If you used an affected build on a design of the kind described, run it again
with a build that has the correction. Refused designs and faults that stop
with an error are not listed.

Snapshots and libraries of older builds are rejected; compile the sources
again.

## Corrected after commit 0163cdff (2026-12-24)

Builds up to and including 0163cdff are affected.

### VHDL: `unsigned` constants read as negative

A constant of `unsigned` with a literal value, or an `unsigned` generic, whose
first bit is `'1'` could be extended with ones when the other operand was wider
or was an integer. Vectors used with `numeric_std_unsigned` or
`numeric_bit_unsigned` were affected as well.

```vhdl
constant k : unsigned(7 downto 0) := x"F0";
constant s : unsigned(4 downto 0) := "10000";
constant p : unsigned(3 downto 0) := "1000";
```

| Expression | Wrong result | Right result |
| --- | --- | --- |
| `k = 240` | false | true |
| `k = "011110000"` | false | true |
| `s + to_unsigned(6, 6)` | 54 | 22 |
| `p * 2` | 240 | 16 |

Recheck sums, products, quotients, remainders and comparisons with such an
operand. Signals, variables and constants whose value is a call of
`to_unsigned` were right.

### VHDL: a generic passed down two levels had the default value

When a unit passed its own generic to a unit below it (`generic map (g => g)`),
the lower unit could use the default value of its own `g`. This happened when
the value given at the top was a literal, an aggregate, a concatenation, a
slice, an element or the result of a function.

It affected vectors, strings, records and arrays, with direct and with
component instantiation. Integer, Boolean, enumeration, time and real generics
were right, and so were generics whose value was only the name of a constant.

### VHDL: `signed` generics without an index range read as unsigned

`generic (g : signed)` given a literal, or with an aggregate as its default,
could be read as an unsigned number: `"111"` as 7, not as -1.

### VHDL: generate conditions that compare a vector with a number

A condition such as `if g > 4 generate`, with `g` an `unsigned` or `signed`
generic, could select the wrong branch. The same applies to a comparison of
two such vectors of different lengths. A condition that does arithmetic on the
vector (`g + 1 = 11`) is now an error.

## Known wrong results, not corrected yet

- **SystemVerilog, class in a parameterized module.** A property such as
  `logic [N-1:0] bus` can be stored with the width of the default value of
  `N`, which cuts assigned values. It happens when the design also uses a
  specialization of another parameterized class, such as `B #(2) b;`.
- **UVM, test class declared in a module.** `run_test` creates the test but
  runs none of its phases, and the log ends with 0 errors. Declare UVM classes
  in a package.
- **VHDL, expression given to a Verilog parameter.** An expression over a
  generic, such as `P => u + 1`, can be computed from the default value of the
  generic. The generic by itself (`P => u`) is right.
- **VHDL, alias of a constant without a subtype.** With `alias a is c;`,
  `a * 2` of an UNSIGNED constant and any use of a SIGNED or negative INTEGER
  one can be wrong. State the subtype: `alias a : signed(3 downto 0) is c;`.
- **VHDL, configuration specification.** In `generic map (g => not gg)`, `gg`
  is read as the default value of the component's generic.
- **VHDL, generic of a block.** A generic with a range of its own has the
  range of its actual.
- **SDF, conditional delays.** An entry such as
  `(COND !s (IOPATH a y (7) (7)))` can set the delay of a path that the cell
  has under another condition. Check gate-level timing with conditional
  delays by other means.
