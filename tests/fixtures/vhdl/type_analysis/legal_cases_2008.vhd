-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 16 legal type-analysis cases of VHDL-2008; the file must compile (run_type_case.cmake).

-- ==== t01_overload_result_legal ====
-- IEEE 1076-2019 12.5: overloading is resolved by the result type; each context selects one F.
-- Expected: success.
-- fsim-standard: 2008
entity t01 is
end entity;
architecture a of t01 is
  function f return integer is begin return 1; end function;
  function f return boolean is begin return true; end function;
  constant i : integer := f;
  constant b : boolean := f;
begin
end architecture;

-- ==== t04_char_bit_compare_legal ====
-- IEEE 1076-2019 9.3.2/9.2.3: '1' compared with a BIT signal is a BIT literal.
-- Expected: success.
-- fsim-standard: 2008
entity t04 is
end entity;
architecture a of t04 is
  signal b : bit;
  signal r : boolean;
begin
  r <= b = '1';
end architecture;

-- ==== t05_char_std_ulogic_compare_legal ====
-- IEEE 1076-2019 9.3.2: '1' compared with a STD_ULOGIC signal is a STD_ULOGIC literal.
-- Expected: success.
-- fsim-standard: 2008
library ieee;
use ieee.std_logic_1164.all;
entity t05 is
end entity;
architecture a of t05 is
  signal s : std_ulogic;
  signal r : boolean;
begin
  r <= s = '1';
end architecture;

-- ==== t06_universal_constant_legal ====
-- IEEE 1076-2019 9.3.6 and 9.2.2: universal_integer operands convert implicitly to INTEGER.
-- Expected: success.
-- fsim-standard: 2008
entity t06 is
end entity;
architecture a of t06 is
  constant c : integer := 2 * 3;
begin
end architecture;

-- ==== t09_physical_arithmetic_legal ====
-- IEEE 1076-2019 9.2.7: time * integer is TIME; time / time is universal_integer, convertible to INTEGER.
-- Expected: success.
-- fsim-standard: 2008
entity t09 is
end entity;
architecture a of t09 is
begin
  process
    variable t : time := 1 ns;
    variable i : integer;
  begin
    t := t * 2;
    i := t / 2 ns;
    wait;
  end process;
end architecture;

-- ==== t11_concat_string_char_legal ====
-- IEEE 1076-2019 9.2.5: "&" of an array and an element.
-- Expected: success.
-- fsim-standard: 2008
entity t11 is
end entity;
architecture a of t11 is
begin
  process
    variable s : string(1 to 3);
  begin
    s := "ab" & 'c';
    wait;
  end process;
end architecture;

-- ==== t13_condition_bit_2008_legal ====
-- IEEE 1076-2019 9.2.9: condition operator "??" applies implicitly to a BIT condition.
-- Expected: success.
-- fsim-standard: 2008
entity t13 is
end entity;
architecture a of t13 is
  signal s : bit;
  signal o : bit;
begin
  process (s)
  begin
    if s then
      o <= '1';
    end if;
  end process;
end architecture;

-- ==== t16_record_equality_legal ====
-- IEEE 1076-2019 9.2.3: = and /= are predefined for every non-file type, including records.
-- Expected: success.
-- fsim-standard: 2008
entity t16 is
end entity;
architecture a of t16 is
  type rec is record
    a : integer;
  end record;
begin
  process
    variable r1, r2 : rec;
    variable b : boolean;
  begin
    b := r1 = r2;
    wait;
  end process;
end architecture;

-- ==== t18_conversion_legal ====
-- IEEE 1076-2019 9.3.6: integer(r) converts between closely related numeric types.
-- Expected: success.
-- fsim-standard: 2008
entity t18 is
end entity;
architecture a of t18 is
begin
  process
    variable r : real := 1.0;
    variable i : integer;
  begin
    i := integer(r);
    wait;
  end process;
end architecture;

-- ==== t20_qualified_legal ====
-- IEEE 1076-2019 9.3.5: bit'('1') qualifies the literal as BIT.
-- Expected: success.
-- fsim-standard: 2008
entity t20 is
end entity;
architecture a of t20 is
begin
  process
    variable b : bit;
  begin
    b := bit'('1');
    wait;
  end process;
end architecture;

-- ==== t23_null_assign_legal ====
-- IEEE 1076-2019 9.3.2: null is the null literal of the access type given by context.
-- Expected: success.
-- fsim-standard: 2008
entity t23 is
end entity;
architecture a of t23 is
  type ptr is access integer;
begin
  process
    variable p : ptr;
  begin
    p := null;
    wait;
  end process;
end architecture;

-- ==== t25_to_string_enumeration_legal ====
-- IEEE 1076-2019 5.2.6: TO_STRING is implicitly declared for scalar types from VHDL-2008.
-- Expected: success.
-- fsim-standard: 2008
entity t25 is
end entity;
architecture a of t25 is
begin
  process
    variable s : string(1 to 5);
  begin
    s := to_string(true);
    wait;
  end process;
end architecture;

-- ==== t26_length_attribute_legal ====
-- IEEE 1076-2019 16.2: A'LENGTH yields universal_integer, usable as an INTEGER.
-- Expected: success.
-- fsim-standard: 2008
entity t26 is
end entity;
architecture a of t26 is
begin
  process
    variable v : bit_vector(1 to 4);
    variable n : integer;
  begin
    n := v'length;
    wait;
  end process;
end architecture;

-- ==== t34_new_integer_type_universal_legal ====
-- IEEE 1076-2019 9.3.6, 12.5: a universal_integer literal converts implicitly
-- to the declared integer type; conversion to INTEGER is explicit (9.3.6).
-- fsim-standard: 2008
entity t34 is
end entity;
architecture a of t34 is
  type level is range 0 to 7;
begin
  process
    variable l : level := 3;
    variable k : integer;
  begin
    l := l + 1;
    k := integer(l);
    wait;
  end process;
end architecture;

-- ==== t44_to_bstring_aliases_2008_legal ====
-- IEEE 1076-2008 5.3.2.4 (p. 51) and 16.3 (p. 265): TO_BSTRING, TO_BINARY_STRING, TO_OCTAL_STRING and TO_HEX_STRING are aliases of BIT_VECTOR's TO_STRING, TO_OSTRING, TO_HSTRING.
-- Expected: success.
-- fsim-standard: 2008
entity t44 is
end entity;
architecture a of t44 is
  constant v : bit_vector(1 to 6) := "101110";
  constant a : string := to_bstring(v);
  constant b : string := to_binary_string(v);
  constant c : string := to_octal_string(v);
  constant d : string := to_hex_string(v & "00");
  constant e : boolean := to_bstring(v) = to_string(v);
begin
end architecture;

-- ==== t53_variable_actual_variable_formal_legal ====
-- IEEE 1076-2019 4.2.2.2, 6.5.7.1: a variable is the actual of a formal
-- parameter of class variable, positionally and by name.
-- Expected: success.
-- fsim-standard: 2008
entity t53 is
end entity;
architecture a of t53 is
  procedure set_one(variable v : out integer) is
  begin
    v := 1;
  end procedure;
begin
  process
    variable x : integer;
  begin
    set_one(x);
    set_one(v => x);
    wait;
  end process;
end architecture;
