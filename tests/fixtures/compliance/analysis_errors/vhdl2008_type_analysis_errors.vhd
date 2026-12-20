-- fsim-expect: FSIM-VHDL-TYPE-002 std=2008 lines=25-39
-- fsim-expect: FSIM-VHDL-TYPE-002 std=2008 lines=42-56
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=59-68
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=71-86
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=89-102
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=105-118
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=121-136
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=139-156
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=159-173
-- fsim-expect: FSIM-VHDL-TYPE-002 std=2008 lines=176-190
-- fsim-expect: FSIM-VHDL-TYPE-002 std=2008 lines=193-207
-- fsim-expect: FSIM-VHDL-TYPE-003 std=2008 lines=210-224
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=227-241
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=244-260
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=263-279
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=282-298
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 lines=301-316
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 lines=319-329
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 lines=332-341
-- fsim-expect: FSIM-VHDL-ASSOC-001 std=2008 lines=344-362
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== t02_ambiguous_procedure ====
-- IEEE 1076-2019 12.5: '1' is both a BIT and a CHARACTER literal, so p('1') has two interpretations.
-- Expected: FSIM-VHDL-TYPE-002.
-- fsim-standard: 2008
entity t02 is
end entity;
architecture a of t02 is
  procedure p(x : bit) is begin end procedure;
  procedure p(x : character) is begin end procedure;
begin
  process
  begin
    p('1');
    wait;
  end process;
end architecture;

-- ==== t03_string_literal_overloads ====
-- IEEE 1076-2019 9.3.2/12.5: "101" is a STRING and a BIT_VECTOR literal; both overloads fit.
-- Expected: FSIM-VHDL-TYPE-002.
-- fsim-standard: 2008
entity t03 is
end entity;
architecture a of t03 is
  procedure p(s : string) is begin end procedure;
  procedure p(s : bit_vector) is begin end procedure;
begin
  process
  begin
    p("101");
    wait;
  end process;
end architecture;

-- ==== t07_real_to_integer ====
-- IEEE 1076-2019 9.2.7: universal_real * universal_integer has no predefined operator; no interpretation fits.
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2008
entity t07 is
end entity;
architecture a of t07 is
  signal x : integer;
begin
  x <= 1.5 * 2;
end architecture;

-- ==== t08_integer_plus_real ====
-- IEEE 1076-2019 9.2.2: "+" does not mix INTEGER and REAL operands.
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2008
entity t08 is
end entity;
architecture a of t08 is
begin
  process
    variable i : integer := 1;
    variable r : real := 1.0;
    variable k : integer;
  begin
    k := i + r;
    wait;
  end process;
end architecture;

-- ==== t10_time_times_time ====
-- IEEE 1076-2019 9.2.7: no "*" takes two TIME operands.
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2008
entity t10 is
end entity;
architecture a of t10 is
begin
  process
    variable t : time := 1 ns;
  begin
    t := t * t;
    wait;
  end process;
end architecture;

-- ==== t12_concat_string_integer ====
-- IEEE 1076-2019 9.2.5: no "&" takes a string and an integer.
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2008
entity t12 is
end entity;
architecture a of t12 is
begin
  process
    variable s : string(1 to 3);
  begin
    s := "ab" & 1;
    wait;
  end process;
end architecture;

-- ==== t15_condition_integer_2008 ====
-- IEEE 1076-2019 10.8/9.2.9: INTEGER has no "??" operator, so the condition is not BOOLEAN.
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2008
entity t15 is
end entity;
architecture a of t15 is
begin
  process
    variable i : integer := 1;
  begin
    if i then
      null;
    end if;
    wait;
  end process;
end architecture;

-- ==== t17_record_less_than ====
-- IEEE 1076-2019 9.2.3: ordering operators exist only for scalar and discrete-array types, not records.
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2008
entity t17 is
end entity;
architecture a of t17 is
  type rec is record
    a : integer;
  end record;
begin
  process
    variable r1, r2 : rec;
    variable b : boolean;
  begin
    b := r1 < r2;
    wait;
  end process;
end architecture;

-- ==== t19_bit_vector_from_integer ====
-- IEEE 1076-2019 9.3.6: an integer type is not closely related to an array type.
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2008
entity t19 is
end entity;
architecture a of t19 is
begin
  process
    variable i : integer := 1;
    variable v : bit_vector(1 to 4);
  begin
    v := bit_vector(i);
    wait;
  end process;
end architecture;

-- ==== t21_aggregate_overloads ====
-- IEEE 1076-2019 9.3.3.1 and 12.5: the aggregate ('0','1') fits both BIT_VECTOR and STRING formals; the context leaves two interpretations.
-- Expected: FSIM-VHDL-TYPE-002.
-- fsim-standard: 2008
entity t21 is
end entity;
architecture a of t21 is
  procedure p(x : bit_vector) is begin end procedure;
  procedure p(x : string) is begin end procedure;
begin
  process
  begin
    p(('0', '1'));
    wait;
  end process;
end architecture;

-- ==== t22_aggregate_no_context ====
-- IEEE 1076-2019 9.3.3.1/12.5: the aggregates' type comes from context alone, and the "=" of every
-- visible composite type fits, so the expression is ambiguous.
-- Expected: FSIM-VHDL-TYPE-002.
-- fsim-standard: 2008
entity t22 is
end entity;
architecture a of t22 is
begin
  process
    variable b : boolean;
  begin
    b := (1, 2) = (1, 2);
    wait;
  end process;
end architecture;

-- ==== t24_null_equals_null ====
-- IEEE 1076-2019 9.3.6/9.3.2: the operand of a type conversion is typed alone, so null gets no type.
-- Expected: FSIM-VHDL-TYPE-003.
-- fsim-standard: 2008
entity t24 is
end entity;
architecture a of t24 is
  type ptr is access integer;
begin
  process
    variable p : ptr;
  begin
    p := ptr(null);
    wait;
  end process;
end architecture;

-- ==== t28_event_on_variable ====
-- IEEE 1076-2019 16.5.2.1: S'EVENT requires a signal prefix; a variable prefix has no such attribute.
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2008
entity t28 is
end entity;
architecture a of t28 is
begin
  process
    variable v : bit;
    variable b : boolean;
  begin
    b := v'event;
    wait;
  end process;
end architecture;

-- ==== t31_new_integer_type_to_integer ====
-- IEEE 1076-2019 5.2.3.1: an integer type definition defines a new type,
-- distinct from INTEGER; a value of it is not assignable to INTEGER (10.6.2.1).
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2008
entity t31 is
end entity;
architecture a of t31 is
  type level is range 0 to 7;
begin
  process
    variable l : level := 3;
    variable k : integer;
  begin
    k := l;
    wait;
  end process;
end architecture;

-- ==== t32_new_integer_type_plus_integer ====
-- IEEE 1076-2019 5.2.3.1, 9.2.6: "+" of a declared integer type takes two
-- operands of that type; LEVEL and INTEGER do not mix.
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2008
entity t32 is
end entity;
architecture a of t32 is
  type level is range 0 to 7;
begin
  process
    variable l : level := 3;
    variable i : integer := 1;
  begin
    l := l + i;
    wait;
  end process;
end architecture;

-- ==== t33_new_floating_type_to_real ====
-- IEEE 1076-2019 5.2.5.1: a floating type definition defines a new type,
-- distinct from REAL.
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2008
entity t33 is
end entity;
architecture a of t33 is
  type ratio is range 0.0 to 1.0;
begin
  process
    variable q : ratio := 0.5;
    variable r : real;
  begin
    r := q;
    wait;
  end process;
end architecture;

-- ==== t49_alias_signature_no_match ====
-- IEEE 1076-2019 6.6.3: the signature of a subprogram alias shall match the
-- parameter and result type profile of exactly one explicit subprogram its
-- name denotes; no PICK takes a REAL.
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2008
package t49_pkg is
  function pick(x : integer) return integer;
  function pick(x : boolean) return integer;
end package;
use work.t49_pkg.all;
entity t49 is
end entity;
architecture a of t49 is
  alias pick_real is pick [real return integer];
begin
end architecture;

-- ==== t50_alias_signature_standard_no_match ====
-- IEEE 1076-2019 6.6.3, 16.3: no STANDARD "+" has an INTEGER and a REAL
-- operand, so the signature of the alias matches none of the operations the
-- designator denotes.
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2008
entity t50 is
end entity;
architecture a of t50 is
  alias "+" is "+" [integer, real return real];
begin
end architecture;

-- ==== t51_alias_signature_procedure_for_function ====
-- IEEE 1076-2019 6.6.3: a signature without a return type matches a
-- procedure's profile only; "+" of INTEGER is a function.
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2008
entity t51 is
end entity;
architecture a of t51 is
  alias "+" is "+" [integer, integer];
begin
end architecture;

-- ==== t52_signal_actual_variable_formal ====
-- IEEE 1076-2019 4.2.2.2, 6.5.7.1: the actual associated with a formal
-- parameter of class variable shall be a variable; S is a signal.
-- Expected: FSIM-VHDL-ASSOC-001.
-- fsim-standard: 2008
entity t52 is
end entity;
architecture a of t52 is
  signal s : integer := 0;
  procedure set_one(variable v : out integer) is
  begin
    v := 1;
  end procedure;
begin
  process
  begin
    set_one(s);
    wait;
  end process;
end architecture;
