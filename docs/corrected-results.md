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

### VHDL: a generic map written in another order than the generic clause

With `generic (w : positive := 8; g : std_logic_vector(w-1 downto 0))`, the map
`generic map (g => (others => '1'), w => 4)` gave `g` 8 elements, the default of
`w`, because `g` was written first. The value of `g` was then 255, not 15.

### VHDL: a generic could have the index range of its actual

With `generic (g : unsigned(7 downto 4))` and `generic map (g => c)`, `g` could
have the range of `c`, so `g'left`, a slice or an element of `g` could be wrong.
This affected the generics of blocks, entities and components.

### VHDL: a value of the wrong length given to an array generic

The value of an array generic with a constrained subtype must have as many
elements as the subtype. For a generic of an array type declared in the design, such as
`type vec is array (integer range <>) of integer`, with a constrained subtype
of 8 elements, `generic map (g => a & b)` was accepted when `a & b` had fewer
elements. The missing elements at the left were 0 or `'0'`. Slices, named
constants and values with too many elements could be accepted as well. A literal
such as `"1111"` for `unsigned(7 downto 0)` was read as 255. All of these are
now errors.

### VHDL: a constant copied to the other index direction was reversed

```vhdl
constant k : integer_vector(0 to 3) := (0 => 10, 1 => 20, 2 => 30, 3 => 40);
constant z : integer_vector(3 downto 0) := k;
```

`z(3)` was 40 and is now 10: the elements keep their order from left to right.
This affected constants and signals of an architecture whose initial value is
the name of such a constant, for arrays of integers, reals, times, Booleans,
enumerations, records and vectors. Constants of a package were right, and so
were `bit_vector` and `std_logic_vector`.

With an array type declared in the design, an element of such a constant read
with a fixed index (`z(3)`) was wrong as well, also when only the bounds
differed (`constant z : ints(1 to 2) := k`, with `k` of range `2 to 3`), and in
a package.

### VHDL: a qualified aggregate with named elements was reversed

```vhdl
signal s : integer_vector(2 downto 0) := integer_vector'(0 => 11, 1 => 22, 2 => 33);
```

`s(2)` was 33 and is now 11. The aggregate has the range `0 to 2`, and its
elements keep their order from left to right. This affected initial values of
constants and signals, and generics. Assignments in a process were right.

### VHDL: array generics with an index range of the other direction

- `generic map (p => (1 => 'Z', 3 => '1', 2 => '0'))` for a generic of a
  component, bound to an entity whose generic has the other direction, reversed
  the value.
- A `bit_vector` or `std_logic_vector` generic whose default names a constant
  of a package body with the other direction
  (`generic (g : bit_vector(0 to 3) := k)`, `k` of range `3 downto 0`) was
  reversed. A loop over the range of such a generic (`for i in g'range`) could
  use the constant's range.

### VHDL: generics of a component read by its binding or its port defaults

This affected instances of components:

- `for all : c use entity work.e generic map (g => r.f)`, with `r` a generic of
  the component, gave `g` the bits of the whole record. An expression such as
  `not gg` read the default value of `gg`.
- A generic of the component associated with `open` could give the entity's own
  default in place of the component's.
- The default of a port of the component that reads the component's generics
  (`port (i : in integer := a * 10)`) could read another generic when the
  entity declares its generics in another order.

### VHDL: a generic given a field of a record constant

`generic map (n => c.count)` with `c` a record constant gave a scalar generic
the bits of the whole record. This affected Boolean and enumeration generics of
entities and components, and integer, Boolean, enumeration and time generics of
blocks.

### VHDL: a vector generic passed to a Verilog parameter

When a VHDL unit passed its own generic to a parameter of a Verilog module, the
parameter could have the default value of the generic.

### VHDL: `signed` generics without an index range read as unsigned

`generic (g : signed)` given a literal, or with an aggregate as its default,
could be read as an unsigned number: `"111"` as 7, not as -1.

### VHDL: generate conditions that compare a vector with a number

A condition such as `if g > 4 generate`, with `g` an `unsigned` or `signed`
generic, could select the wrong branch. The same applies to a comparison of
two such vectors of different lengths. A condition that does arithmetic on the
vector (`g + 1 = 11`) is now an error.

## Known wrong results, not corrected yet

This list is not complete. It has the known faults most likely to be met in
ordinary designs; fsim has others, in rarer forms, and a design that is not
described here can still be affected. Check results that matter against a second
simulator.

- **VHDL, elements of a `boolean_vector` generic.** In a block or a package
  instance, `g(i)` in a generate condition or in a constant of the package can
  read another element when the index range of the generic's value is not the
  one its declaration gives. The same read in a process is right.
- **VHDL, generate condition on an element of a block's generic.** When the
  generic map of a block gives a vector element by element
  (`g(0) => '1', g(1) => '1'`) and the range of the generic names an earlier
  generic, `if g(1) = '1' generate` can take the wrong branch. The same read in
  a process is right.
- **VHDL, output port of a component associated in part.** With
  `port map (z => o(1 downto 0))` in a configuration specification, the other
  elements of the component's port `o` are `'U'`, not the port's default value.
- **VHDL, port without an index range below a component.** An entity port
  `q : in bit_vector` associated with a component port that has the range
  `5 to 7` reads its range as `0 to 2` when the component's port is left out of
  the port map. The elements are right.
- **VHDL, constant of an else branch.** In `else generate`, a constant whose
  value names an outer constant reads a constant of the same name declared later
  in that branch.
- **VHDL, default value of a block's output port.** When the port of a block is
  associated with a slice of a signal, the port's default value is lost.
- **VHDL, component generic computed from another one.** With
  `generic (depth : integer := 16; half : integer := depth / 2)` in a component
  and only `depth => 1024` in the generic map, `half` is 8, from the default of
  `depth`, and not 512. In an entity instantiated directly it is right.
- **VHDL, unconstrained generic of an entity below a component.** When the
  component gives the generic an index range and the entity does not, the
  entity's generic has the range of the actual, and not the component's.
- **VHDL, qualified aggregate in a port map.** The elements of
  `port map (q => std_logic_vector'(0 => '1', 1 => '0'))` are reversed when the
  port has a `downto` range.
- **VHDL component of a Verilog module.** `generic map (6, 9)`, by position,
  follows the order of the parameters in the module and not of the generics in
  the component, so values can be swapped; ports by position likewise. A
  generic left out of the map gets the module's default, not the component's.
  Maps by name are right.
- **SystemVerilog, processes forked in a `foreach` loop.** In
  `foreach (a[i]) begin automatic int j = i; fork ... join_none end` every
  process sees the last value of `j`. A `for` loop is right.
- **SystemVerilog, bits of a named type with another range.** With
  `typedef logic [0:4] t; t v;`, the bits of `v` are numbered as for `[4:0]`:
  after `v = 1`, `v[4]` is 0 and `v[0]` is 1. The same holds for `[6:2]`. A
  range written in the declaration of the variable itself is right.
- **SystemVerilog, negative zero as a condition.** `if (z)` with a `real` of
  -0.0 is taken as true.
- **SystemVerilog, functional coverage percentages.** Do not sign off on them
  when a covergroup has one of these forms: a cross of variables or of
  coverpoints without a label (stays at 0); a value that is in two bins, or in
  a bin and a transition (counts once); `ignore_bins` or `illegal_bins` values
  that are also listed in an array of bins (stay in the total); a `default`
  bin (counts); a coverpoint with a declared type; `intersect` with a named
  value; a cross bin with a guard.
- **UVM, field macros of arrays.** `copy` and `clone` lose the contents of
  members declared with `uvm_field_queue_int` or `uvm_field_array_int`, and
  `compare` ignores a queue. They also copy members that have no field macro.
- **VPI, class properties.** A foreign tool that reads a `real` or `shortreal`
  property of an object gets its encoding as a number (1.5 reads as about
  4.6e18), and a value it writes is stored wrong. Properties of enumeration,
  structure or parameter-dependent types can report a size of 1.
- **SystemVerilog, missing entry of an associative array.** With elements of
  `logic` type of up to 64 bits, `r = mem[addr]` gives 0 and not x when `mem`
  has no entry for `addr`, and `count[key]++` on a missing entry gives 1 and
  not x. fsim prints a warning at each such read. The interpreter engine
  (`simulate --engine interpreter`) gives x, as do wider elements.
- **SystemVerilog, class task that waits.** In a task of a class, a value
  assigned to an array or queue of the same object after a wait is lost when
  the assignment is part of the waiting statement: `#1 a[1] = 5;`,
  `@(posedge clk) begin q.push_back(d); end`, `a[1] = #1 5;`. The same applies
  to an array element passed to an output argument of a task. An assignment in a
  statement of its own after the wait (`#1; a[1] = 5;`) is right.
- **SystemVerilog, class task that waits for its own array.** In a task of a
  class, `wait (q.size() > 0)` or `@(a[1])` on an array or queue of the same
  object does not resume when another process changes it.
- **SystemVerilog, unknown values in a structure held by a class.** When a
  class has a property of an unpacked structure type whose members are all
  integral, such as `typedef struct { logic [7:0] a; int b; } t; t u;`, the
  `logic` members store x and z as 0, and start at 0 instead of x. So
  `u.a === 'x` is false. Packed structures, structures with a string member,
  arrays and queues of structures, and structures outside classes are right.
- **SystemVerilog, class property of another class's type.** A property such as
  `C #(16)::pair_t p`, with `pair_t` a structure whose size depends on the
  parameter of `C`, has the size that the default value gives.
- **SystemVerilog, class in a parameterized module.** A property such as
  `logic [N-1:0] bus` can be stored with the width of the default value of
  `N`, which cuts assigned values. It happens when the design also uses a
  specialization of another parameterized class, such as `B #(2) b;`.
- **SystemVerilog, class type sized by a class parameter.** In
  `class V #(int N = 1); typedef logic [N-1:0] v_t; v_t v;` the property `v`
  read or written through a handle (`h.v`) has the width of the default value
  of `N`: with `V #(8) h`, `h.v = 8'ha5` stores one bit. The same applies to
  structures, unions and enumerations sized by a class parameter, and to
  `$bits(h.v)`. A property written with its range (`logic [N-1:0] v`) is right,
  and so are methods of the class that use a vector `v`.
- **SystemVerilog, array in a class with a value parameter.** In
  `class F #(int W = 1); logic [W-1:0] q[$];` the elements read through a
  handle (`h.q[0]`) have the width of the default value of `W`, and a write to
  one bit of an element (`h.q[0][9] = 0`) can have no effect. Fixed-size,
  dynamic and associative arrays are affected as well. Methods of the class
  that use the array are right.
- **UVM, test class declared in a module.** `run_test` creates the test but
  runs none of its phases, and the log ends with 0 errors. Declare UVM classes
  in a package.
- **VHDL, value given to a Verilog parameter.** The parameter can get the
  default value of a generic or a wrong value when the actual is an expression
  over a generic (`P => u + 1`), an alias or an element of one, a generic of an
  array of vectors or of BOOLEAN, of a record or of REAL, a STRING given to a
  parameter without a type, a null vector, or a STD_LOGIC other than `'0'` and
  `'1'`. A generic that is an integer, a BOOLEAN or a vector of STD_LOGIC,
  UNSIGNED or SIGNED is right.
- **VHDL, alias of a constant without a subtype.** With `alias a is c;`,
  `a * 2` of an UNSIGNED constant and any use of a SIGNED or negative INTEGER
  one can be wrong. State the subtype: `alias a : signed(3 downto 0) is c;`.
- **VHDL, joined elements of an array of vectors given to a generic.** With
  `type words is array (natural range <>) of std_logic_vector(3 downto 0)`
  and `generic (g : words)`, the map `g => k(1) & k(4)`, with `k` of type
  `words`, gives `g` one element for each bit. The same expression in a
  constant, a signal or a process is right.
- **VHDL, REAL generic given a qualified expression.** A generic given
  `real'(2.5)` and passed on to an instance below arrives there with a wrong
  value.
- **VHDL, weak values and the Synopsys packages.** With `std_logic_unsigned`,
  `std_logic_signed` and `std_logic_arith`, a vector with `'L'` or `'H'`
  elements compared with a literal (`v = "0101"`) is FALSE at run time where
  the package gives TRUE. Compared with a signal or a constant it is right.
- **VHDL, `s = s` with metavalues and `numeric_std_unsigned`.** At run time it
  is TRUE and `s /= s` FALSE; the package gives FALSE and TRUE.
- **SDF, conditional delays.** An entry such as
  `(COND !s (IOPATH a y (7) (7)))` can set the delay of a path that the cell
  has under another condition. Check gate-level timing with conditional
  delays by other means.
