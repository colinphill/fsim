-- fsim: top=bf_vhdl_call_result_null_slice_equality(sim) top=bf_vhdl_call_result_relations(sim) top=bf_vhdl_call_result_runtime_slice_other_length(sim) top=bf_vhdl_case_open_selectors top=vhdl_case_choice_attribute_function_2008(sim) top=vhdl_case_choice_concatenation_2008(sim) top=vhdl_case_choice_locally_static(sim) top=vhdl_case_concatenation_choice(test) top=vhdl_character_array_context_batch57(sim) top=vhdl_character_literal_alias_context_batch56(sim) top=character_type(sim) top=e5_completion_links(test) top=q03_cfg top=v10_component_extended(t) top=k3_component_formal_order top=component_binding_bitvector_generic_batch56(sim) top=component_binding_character_generic_batch56(sim) top=component_binding_generic_dependent_default_batch56(sim) top=component_binding_generic_overlay_batch56(sim) top=component_composite_generic_default_batch57(sim) top=component_binding_one_base_type(sim) top=component_binding_local_defaults_by_name(sim) std=2008 top=component_binding_generic_map_ports(sim) top=bf_vhdl_runtime_range_values(sim)
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 23 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_vhdl_call_result_null_slice_equality ====
-- A null slice, of a function's result with bounds only run time gives,
-- equals another null array and no non-null one (9.2.3).
entity bf_vhdl_call_result_null_slice_equality is end;
architecture sim of bf_vhdl_call_result_null_slice_equality is
  type iv is array (natural range <>) of integer;
  constant c : iv(1 to 8) := (1, 2, 3, 4, 1, 2, 3, 0);
  function id(s : iv) return iv is begin return s; end;
begin
  process
    variable v : iv(1 to 8) := (1, 2, 3, 4, 1, 2, 3, 0);
    variable k : integer := 1; variable m : integer := 3;
  begin
    assert id(v)(m to k) = c(3 to 2) report "null = null" severity failure;
    assert not (id(v)(m to k) /= c(3 to 2)) report "null /= null" severity failure;
    assert id(v)(k to m) /= c(3 to 2) report "non-null /= null" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_call_result_relations ====
-- IEEE 1076-2008 4.2.1, 9.2.3: the result of a function whose return type
-- is unconstrained has the bounds of the value it returns, and a
-- predefined relation compares it with the other operand as it is: arrays
-- of different lengths are unequal, with no error, and order
-- lexicographically, a proper prefix before the longer array. The calls
-- here return values of a length only their actuals give, on either side
-- of =, /=, <, <=, > and >=, against slices with run-time bounds, values
-- of static length and other calls, in a process and in a function body,
-- for STD_LOGIC_VECTOR, BIT_VECTOR and INTEGER_VECTOR results
-- (KF-1219-3: such a call took a guessed width, a false length error).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_call_result_relations is
end entity;

architecture sim of bf_vhdl_call_result_relations is
  function part(v : std_logic_vector; lo, hi : natural) return std_logic_vector is
    variable r : std_logic_vector(1 to hi - lo + 1);
  begin
    r := v(v'left + lo to v'left + hi);
    return r;
  end function;

  function bits(n, len : natural) return bit_vector is
    variable r : bit_vector(len - 1 downto 0);
    variable k : natural := n;
  begin
    for i in 0 to len - 1 loop
      r(i) := bit'val(k mod 2);
      k := k / 2;
    end loop;
    return r;
  end function;

  function ints(first, len : integer) return integer_vector is
    variable r : integer_vector(0 to len - 1);
  begin
    for i in r'range loop
      r(i) := first + i;
    end loop;
    return r;
  end function;

  -- Relations in a function body.
  function same_part(v : std_logic_vector; lo, hi : natural;
                     w : std_logic_vector) return boolean is
  begin
    return part(v, lo, hi) = w;
  end function;

  function before(a, b : natural; len_a, len_b : natural) return boolean is
  begin
    return bits(a, len_a) < bits(b, len_b);
  end function;
begin
  process
    variable u : std_logic_vector(0 to 9) := "01XZUWLH-0";
    variable n : natural := 0;
  begin
    for lo in 0 to 9 loop
      for len in 1 to 10 loop
        exit when len > 10 - lo;
        -- The call on either side, against a slice with run-time bounds.
        assert part(u, lo, lo + len - 1) = u(lo to lo + len - 1)
          report "part = slice " & integer'image(lo) & " " & integer'image(len)
          severity failure;
        assert u(lo to lo + len - 1) = part(u, lo, lo + len - 1)
          report "slice = part" severity failure;
        assert not (part(u, lo, lo + len - 1) /= u(lo to lo + len - 1))
          report "part /= slice" severity failure;
        -- Against a value of static length: equal only at length 2.
        if part(u, lo, lo + len - 1) = "01" then
          n := n + 1;
        end if;
        if "01" /= part(u, lo, lo + len - 1) then
          n := n + 100;
        end if;
        -- Two calls of different lengths are unequal.
        assert part(u, lo, lo + len - 1) /= part(u, 0, 10 - 1) or len = 10
          report "part /= part" severity failure;
        assert same_part(u, lo, lo + len - 1, u(lo to lo + len - 1))
          report "same_part" severity failure;
      end loop;
    end loop;
    -- "01" is u(0 to 1) only; 54 other (lo, len) pairs.
    assert n = 1 + 100 * 54 report "count " & integer'image(n) severity failure;
    -- Orderings: lexicographic, a proper prefix first.
    assert bits(2, 3) < bits(3, 3) report "010 < 011" severity failure;
    assert bits(1, 2) < bits(2, 3) report "01 < 010" severity failure;
    assert not (bits(2, 3) < bits(1, 2)) report "not 010 < 01" severity failure;
    assert bits(2, 3) > bits(1, 2) report "010 > 01" severity failure;
    assert bits(5, 3) >= bits(5, 3) report "101 >= 101" severity failure;
    assert bits(5, 3) <= "110" report "101 <= 110" severity failure;
    assert "11" > bits(5, 3) report "11 > 101" severity failure;
    assert "1" < bits(5, 3) report "1 < 101 (prefix)" severity failure;
    assert before(1, 2, 2, 3) and not before(2, 1, 3, 2) report "before" severity failure;
    -- INTEGER_VECTOR results.
    assert ints(3, 4) = (3, 4, 5, 6) report "ints =" severity failure;
    assert ints(3, 4) /= ints(3, 3) report "ints /= shorter" severity failure;
    assert ints(3, 3) < ints(3, 4) report "ints prefix <" severity failure;
    assert ints(4, 1) > ints(3, 4) report "ints >" severity failure;
    -- Controls: a STRING result and two slices.
    assert integer'image(42) & "" = "42" report "string control" severity failure;
    assert u(2 to 4) = u(2 to 4) report "slice control" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_call_result_runtime_slice_other_length ====
-- A slice with run-time bounds of a function's result compared with an
-- array of another length is unequal, with no error (9.2.3), and orders
-- element by element.
entity bf_vhdl_call_result_runtime_slice_other_length is
end entity;

architecture sim of bf_vhdl_call_result_runtime_slice_other_length is
  constant c2 : bit_vector(1 to 2) := "11";
  constant c3 : bit_vector(1 to 3) := "111";
  function mk(l, r : integer) return bit_vector is
    variable a : bit_vector(l to r) := (others => '1');
  begin
    return a;
  end function;
begin
  process
    variable k : integer := 4;
    variable m : integer := 6;
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
  begin
    check(not (mk(3, 10)(k to m) = c2), "= other length");
    check(c2 /= mk(3, 10)(k to m), "/= other length");
    check(mk(3, 10)(k to m) = c3, "= same length");
    check(c2 < mk(3, 10)(k to m), "< proper prefix");
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_case_open_selectors ====
-- A case expression of an array type whose subtype is not locally static
-- (IEEE 1076-2008 10.9): its choices have one length, and the value's length
-- is compared with it only when the statement runs.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_case_open_selectors_leaf is
  generic (name : string := "fast"; code : bit_vector := "10");
  port (which : out natural; by_code : out natural);
end entity;

architecture rtl of bf_vhdl_case_open_selectors_leaf is
begin
  process
  begin
    case name is
      when "fast" => which <= 1;
      when "slow" => which <= 2;
      when others => which <= 3;
    end case;
    case code is
      when "01" => by_code <= 1;
      when "10" => by_code <= 2;
      when others => by_code <= 3;
    end case;
    wait;
  end process;
end architecture;

entity bf_vhdl_case_open_selectors is end entity;

library ieee;
use ieee.std_logic_1164.all;

architecture test of bf_vhdl_case_open_selectors is
  signal a, b, c, d : natural;

  function of_bits(v : bit_vector) return natural is
  begin
    case v is
      when "01" => return 1;
      when "10" | "11" => return 2;
      when others => return 3;
    end case;
  end function;

  function of_logic(v : std_logic_vector) return natural is
  begin
    case v is
      when "0Z1" => return 1;
      when "1--" => return 2;
      when others => return 3;
    end case;
  end function;

  function of_text(v : string) return natural is
  begin
    case v is
      when "ab" => return 1;
      when "cd" | "ef" => return 2;
      when others => return 3;
    end case;
  end function;

  function any_text(v : string) return natural is
  begin
    case v is
      when others => return v'length;
    end case;
  end function;

  -- A choice list for each width: only the arm that runs has to fit.
  function by_width(v : bit_vector) return natural is
  begin
    if v'length = 2 then
      case v is
        when "11" => return 1;
        when others => return 2;
      end case;
    else
      case v is
        when "111" => return 3;
        when others => return 4;
      end case;
    end if;
  end function;

  function letters(first : natural) return string is
    variable result : string(first to first + 1) := "cd";
  begin
    return result;
  end function;

  function of_call(first : natural) return natural is
  begin
    case letters(first) is
      when "ab" => return 1;
      when "cd" => return 2;
      when others => return 3;
    end case;
  end function;
begin
  defaults : entity work.bf_vhdl_case_open_selectors_leaf port map (a, b);
  given : entity work.bf_vhdl_case_open_selectors_leaf
    generic map ("slow", "01") port map (c, d);

  process
    variable pair : bit_vector(5 downto 4) := "10";
    variable text : string(3 to 4) := "ef";
  begin
    wait for 1 ns;
    assert a = 1 and b = 2 report "default generics" severity failure;
    assert c = 2 and d = 1 report "given generics" severity failure;
    assert of_bits("01") = 1 report "bits 01" severity failure;
    assert of_bits(pair) = 2 report "bits 10" severity failure;
    assert of_bits("00") = 3 report "bits 00" severity failure;
    assert of_logic("0Z1") = 1 report "logic 0Z1" severity failure;
    assert of_logic("1--") = 2 report "logic 1--" severity failure;
    assert of_logic("101") = 3 report "logic 101" severity failure;
    assert of_text("ab") = 1 report "text ab" severity failure;
    assert of_text(text) = 2 report "text ef" severity failure;
    assert of_text("xy") = 3 report "text xy" severity failure;
    assert any_text("") = 0 and any_text("abc") = 3 report "others alone" severity failure;
    assert by_width("11") = 1 and by_width("10") = 2 report "width 2" severity failure;
    assert by_width("111") = 3 and by_width("110") = 4 report "width 3" severity failure;
    assert of_call(7) = 2 report "a call" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_case_choice_attribute_function_2008 ====
-- IEEE 1076-1993 8.8, 7.4.1 e (2008 10.9, 9.4.2 f): a predefined attribute
-- that is a function, whose prefix is a locally static subtype and whose
-- actual parameter is locally static, is locally static, so T'POS(X),
-- T'VAL(X), T'SUCC(X), T'PRED(X), T'LEFTOF(X) and T'RIGHTOF(X) of an
-- enumeration or integer type with a literal actual are case choices.
-- Expected values from the LRM; not verified on a commercial simulator.
entity vhdl_case_choice_attribute_function_2008 is
end entity;

architecture sim of vhdl_case_choice_attribute_function_2008 is
  type colour is (red, green, blue);
  subtype small is integer range 0 to 9;

  function by_pos(i : natural) return colour is
  begin
    case i is
      when colour'pos(red) => return red;
      when colour'pos(green) => return green;
      when colour'pos(blue) => return blue;
      when others => return red;
    end case;
  end function;

  function by_val(c : colour) return natural is
  begin
    case c is
      when colour'val(0) => return 10;
      when colour'succ(red) => return 11;
      when colour'rightof(green) => return 12;
    end case;
  end function;

  function by_small(i : integer) return natural is
  begin
    case i is
      when small'pred(3) => return 2;
      when small'leftof(5) => return 4;
      when small'val(7) => return 7;
      when others => return 0;
    end case;
  end function;
begin
  process is
  begin
    assert by_pos(0) = red severity failure;
    assert by_pos(2) = blue severity failure;
    assert by_val(red) = 10 severity failure;
    assert by_val(green) = 11 severity failure;
    assert by_val(blue) = 12 severity failure;
    assert by_small(2) = 2 severity failure;
    assert by_small(4) = 4 severity failure;
    assert by_small(7) = 7 severity failure;
    assert by_small(5) = 0 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_case_choice_concatenation_2008 ====
-- IEEE 1076-2008 10.9, 9.4.2: an implicitly defined operator applied to
-- locally static primaries is locally static whatever its operand types, so
-- a constant initialized with "0" & "1" is a case choice (IEEE 1076-1993
-- 7.4.1 requires scalar operands). Expected values from the LRM; not verified on a commercial
-- simulator.
entity vhdl_case_choice_concatenation_2008 is
end entity;

architecture sim of vhdl_case_choice_concatenation_2008 is
  signal sel : bit_vector(1 downto 0) := "01";
  constant c01 : bit_vector(1 downto 0) := "0" & "1";
begin
  process
    variable hit : boolean := false;
  begin
    wait for 1 ns;
    case sel is
      when c01 => hit := true;
      when others => null;
    end case;
    assert hit severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_case_choice_locally_static ====
-- IEEE 1076-2008 10.9, 9.4.2: locally static case choices: a call of a
-- NUMERIC_STD operation with locally static actuals (9.4.2 e), a constant of
-- a locally static subtype (b), an enumeration literal (a), an expression of
-- implicit operators (9.4.2), a range of such bounds, a string literal; in a
-- case statement and a selected signal assignment. Expected values from the
-- LRM; not verified on another simulator.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity vhdl_case_choice_locally_static is
end entity;

architecture sim of vhdl_case_choice_locally_static is
  type color is (red, green, blue);
  constant k : integer := 2;
  constant ku : unsigned(3 downto 0) := "0011";
  signal sel : signed(7 downto 0) := to_signed(3, 8);
  signal u : unsigned(3 downto 0) := "0101";
  signal c : color := green;
  signal i : integer := 2;
  signal o : integer;
begin
  with i select o <= 1 when k, 2 when k + 1 to 10, 0 when others;

  process
    variable hits : integer := 0;
  begin
    wait for 1 ns;
    case sel is
      when to_signed(3, 8) => hits := hits + 1;
      when to_signed(-1, 8) => null;
      when others => null;
    end case;
    case u is
      when ku => null;
      when "0101" => hits := hits + 1;
      when others => null;
    end case;
    case c is
      when red => null;
      when green => hits := hits + 1;
      when blue => null;
    end case;
    case i is
      when k * 2 - 2 => hits := hits + 1;
      when k + 1 to 10 => null;
      when others => null;
    end case;
    assert hits = 4 report "hits " & integer'image(hits) severity failure;
    assert o = 1 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_case_concatenation_choice ====
-- IEEE 1076-2008 10.9, 9.4.2: a case choice is a locally static expression of
-- the selector's type; a concatenation of string literals (or of a character
-- literal and a string literal) with the predefined "&" is locally static,
-- for a BIT_VECTOR and for a STD_LOGIC_VECTOR selector. Expected values from
-- the LRM; also run on Vivado xsim 2025.2.1 (prints PASS).
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_case_concatenation_choice is
end entity;

architecture test of vhdl_case_concatenation_choice is
begin
    process
        variable v : bit_vector(3 downto 0) := "0110";
        variable u : std_logic_vector(3 downto 0) := "1001";
        variable r, q : integer := 0;
    begin
        case v is
            when "01" & "10" => r := 1;
            when "11" & "11" => r := 2;
            when '1' & "000" => r := 4;
            when others => r := 3;
        end case;
        assert r = 1 severity failure;
        v := "1000";
        case v is
            when "01" & "10" => r := 1;
            when '1' & "000" => r := 4;
            when others => r := 3;
        end case;
        assert r = 4 severity failure;
        case u is
            when "10" & "01" => q := 1;
            when "11" & "11" => q := 2;
            when others => q := 3;
        end case;
        assert q = 1 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_character_array_context_batch57 ====

package vhdl_character_array_context_batch57_types is
  type character_array is array (natural range <>) of character;
end package;

use work.vhdl_character_array_context_batch57_types.all;
entity vhdl_character_array_context_batch57 is
end entity;

architecture sim of vhdl_character_array_context_batch57 is
  subtype character_triple is character_array(0 to 2);
  function classify(value : character_array) return integer;
  function make_characters return character_triple;

  function classify(value : character_array) return integer is
  begin
    return value'length;
  end function;

  function make_characters return character_triple is
  begin
    return "abc";
  end function;
begin
  check_context : process
  begin
    assert classify("abc") = 3
      report "FAIL quoted literal did not resolve as a CHARACTER array"
      severity failure;
    assert classify("010") = 3
      report "FAIL BIT-like text was sized as a packed BIT string"
      severity failure;
    assert classify(make_characters) = 3
      report "FAIL parameterless function return lost its array profile"
      severity failure;
    assert false report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== vhdl_character_literal_alias_context_batch56 ====
-- Resolve CHARACTER through a subtype alias for scalar initializers while
-- preserving the ordinal identity of a user enum that shadows CHARACTER.
package vhdl_character_alias_context_pkg is
  subtype st_character is character;
  subtype scalar_character is st_character;
  subtype index_t is integer range 1 to 4;
  type character_array is array (index_t range <>) of st_character;
  subtype character_array_4 is character_array(index_t);
  constant character_z : scalar_character := 'Z';
  constant character_a : scalar_character := 'A';
  constant character_values : character_array_4 := (
    character_array_4'left | character_array_4'right => character_z,
    others => character_a);
end package;

entity vhdl_character_shadow_control_batch56 is
end entity;

architecture sim of vhdl_character_shadow_control_batch56 is
  type character is ('a', 'c');
  type shadow_index_array is array (character range <>) of integer;
  subtype shadow_index_array_2 is shadow_index_array('a' to 'c');
  constant shadow_values : shadow_index_array_2 := (10, 20);
begin
  process
  begin
    assert shadow_values'length = 2
       and shadow_values('a') = 10 and shadow_values('c') = 20
      report "user CHARACTER index bounds lost enumeration ordinals"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

entity vhdl_character_literal_alias_context_batch56 is
end entity;

use work.vhdl_character_alias_context_pkg.all;
architecture sim of vhdl_character_literal_alias_context_batch56 is
  subtype vests_index is integer range 1 to 8;
  subtype vests_scalar_character is character;
  type vests_character_array is array (vests_index range <>) of vests_scalar_character;
  subtype vests_character_array_8 is vests_character_array(vests_index);
  subtype vests_character_index is character range 'a' to 'd';
  type vests_integer_by_character_alias is array (
    vests_character_index range <>) of integer range 1 to integer'high;
  constant vests_character_low : vests_scalar_character := vests_scalar_character'left;
  constant vests_character_z : vests_scalar_character := 'Z';
  constant vests_character_low_array : vests_character_array_8 :=
    (others => vests_character_low);
  constant vests_character_z_array : vests_character_array_8 :=
    (vests_character_array_8'left | vests_character_array_8'right => vests_character_z,
     others => vests_character_low);
begin
  process
    constant local_unconstrained_copy : vests_character_array(vests_index) :=
      vests_character_z_array;
    variable local_constrained_copy : vests_character_array_8 :=
      vests_character_z_array;
  begin
    assert local_unconstrained_copy(1) = 'Z' and
           local_unconstrained_copy(8) = 'Z' and
           local_constrained_copy(1) = 'Z' and
           local_constrained_copy(8) = 'Z' and
           local_constrained_copy(2) = character'val(0) and
           local_unconstrained_copy(7) = character'val(0)
      report "local CHARACTER alias aggregate lost its literal or bounds"
      severity failure;
    report "PASS";
    wait;
  end process;

  process
    variable local_character_indexed_values :
      vests_integer_by_character_alias('a' to 'c');
  begin
    assert local_character_indexed_values'length = 3
      report "CHARACTER subtype alias did not size its indexed array"
      severity failure;
    report "PASS";
    wait;
  end process;

  process
    variable character_copy : character_array_4 := character_values;
  begin
    assert character_copy(1) = 'Z' and character_copy(4) = 'Z'
      report "predefined CHARACTER alias lost its position"
      severity failure;
    report "PASS";
    wait;
  end process;

  shadow_control : entity work.vhdl_character_shadow_control_batch56(sim);
end architecture;


-- ==== vhdl_character_type ====
-- IEEE 1076-2008 5.2.2.1 and 16.3: STD.STANDARD CHARACTER values, from
-- graphic literals, non-graphic names (NUL, DEL, C128), and logic-looking
-- literals ('0') whose context is CHARACTER; 9.2.5: concatenation with a
-- null array operand.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity character_type is
end entity;

architecture sim of character_type is
  type pair_t is record
    tag   : character;
    count : integer;
  end record;
  type chars_t is array (1 to 4) of character;
  type booleans_t is array (integer range <>) of boolean;
  subtype booleans_2_t is booleans_t(1 to 2);
  subtype booleans_4_t is booleans_t(1 to 4);
  subtype booleans_null_t is booleans_t(1 to 0);
  type integers_t is array (integer range <>) of integer;
  subtype integers_1_t is integers_t(1 to 1);
  subtype integers_null_t is integers_t(4 to 3);

  constant letter_c : character := 'C';
  signal pair : pair_t;
begin
  process
    variable failures : natural := 0;
    procedure check(condition : boolean; name : string) is
    begin
      if not condition then
        report "FAIL " & name severity error;
        failures := failures + 1;
      end if;
    end procedure;

    variable ch : character;
    variable digit : character := '7';
    variable chars : chars_t;
    variable low : booleans_2_t := (true, false);
    variable high : booleans_2_t := (false, true);
    variable none : booleans_null_t;
    variable all4 : booleans_4_t;
    variable one : integers_1_t;
    variable no_integers : integers_null_t;
    variable count : integer := 41;
    variable u : unsigned(7 downto 0) := x"10";
  begin
    ch := 'A';
    check(ch = 'A' and ch /= 'a' and ch < 'B', "graphic literal");
    check(character'pos(ch) = 65, "graphic position");
    check(character'pos(letter_c) = 67, "constant initializer");
    check(character'pos(digit) = 55, "digit initializer");
    check(digit = '7' and digit > '0', "digit comparison");
    ch := '0';
    check(character'pos(ch) = 48, "logic-looking literal");
    check(character'pos('1') = 49, "attribute argument");
    chars(1) := NUL;
    chars(2) := DEL;
    chars(3) := C128;
    chars(4) := 'z';
    check(character'pos(chars(1)) = 0, "NUL");
    check(character'pos(chars(2)) = 127, "DEL");
    check(character'pos(chars(3)) = 128, "C128");
    check(chars(4) = 'z', "array element");
    check(character'pos(character'high) = 255, "CHARACTER'HIGH");
    check(character'image(chars(4)) = "'z'", "image");
    case ch is
      when 'A' => check(false, "case 'A'");
      when '0' => null;
      when others => check(false, "case others");
    end case;
    pair.tag <= 'Q';
    wait for 1 ns;
    check(pair.tag = 'Q', "record signal element");

    all4 := (low & high) & none;
    check(all4 = (true, false, false, true), "right null operand");
    all4 := none & (low & high);
    check(all4 = (true, false, false, true), "left null operand");
    one := no_integers & count;
    check(one(1) = 41, "null array and element");

    -- numeric_std widens a STD_ULOGIC operand; it is not a CHARACTER.
    u := u + '1';
    check(to_integer(u) = 17, "numeric_std std_ulogic operand");

    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== e5_completion_links ====
-- IEEE 1076-2008 4.2.1, 4.10, 12.3: each subprogram declaration of an
-- architecture and of a package body is completed by the body of its
-- declarative part whose profile conforms, as analysis links them: two
-- overloads declared ahead of their bodies, the bodies written in the other
-- order. Vivado xsim 2025.2.1 accepts it and prints the same values:
--   q(integer) 7, q(bit) '1', outer 42
package e5_completion_links_pkg is
  function outer return integer;
end package;

package body e5_completion_links_pkg is
  function helper(x : integer) return integer;
  function helper(x : bit) return integer;
  function helper(x : bit) return integer is
  begin
    return 2;
  end function;
  function helper(x : integer) return integer is
  begin
    return x;
  end function;
  function outer return integer is
  begin
    return helper(40) + helper('0');
  end function;
end package body;

entity e5_completion_links is
end entity;

architecture test of e5_completion_links is
  procedure q(x : integer; r : out integer);
  procedure q(x : bit; r : out bit);
  procedure q(x : bit; r : out bit) is
  begin
    r := x;
  end procedure;
  procedure q(x : integer; r : out integer) is
  begin
    r := x + 6;
  end procedure;
begin
  process
    variable i : integer;
    variable b : bit;
  begin
    q(1, i);
    q('1', b);
    report "q(integer) " & integer'image(i);
    report "q(bit) " & bit'image(b);
    report "outer " & integer'image(work.e5_completion_links_pkg.outer);
    assert i = 7 and b = '1' and work.e5_completion_links_pkg.outer = 42
      report "wrong completion" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_h6_q03_component_config ====
-- IEEE 1076-2008 15.4.3, 3.4.3: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): a component configuration naming an extended component. Gate BE H6 LRM-risk probe q03_component_config. Vivado xsim 2025.2.1 passes.
entity q03_leaf is port (o : out integer); end entity;
architecture a of q03_leaf is begin o <= 4; end architecture;
entity q03_component_config is end entity;
architecture t of q03_component_config is
  component \C.x\ is port (o : out integer); end component;
  signal s : integer := 0;
begin
  U1 : \C.x\ port map (o => s);
  process begin wait for 1 ns; if s = 4 then report "PASS"; else report "FAIL s=" & integer'image(s); end if; wait; end process;
end architecture;
configuration q03_cfg of q03_component_config is
  for t
    for U1 : \C.x\ use entity work.q03_leaf(a); end for;
  end for;
end configuration;


-- ==== be_h6_v10_component_extended ====
-- IEEE 1076-2008 15.4.3, 7.3: extended entity, component, generic and port
-- names through binding and configuration (gate BE H6 LRM-risk probe
-- v10_component_extended; found E1, the linker split extended names at '.'). Vivado xsim
-- 2025.2.1 passes.
-- component with an extended name bound by default to the entity of the same name (7.3.3); extended formals (6.5.7)
entity \Ext.C\ is generic (\g.1\ : integer := 0); port (\p.o\ : out integer); end entity;
architecture a of \Ext.C\ is begin \p.o\ <= \g.1\ + 1; end architecture;
entity v10_component_extended is end entity;
architecture t of v10_component_extended is
  component \Ext.C\ is generic (\g.1\ : integer := 0); port (\p.o\ : out integer); end component;
  signal s : integer;
begin
  u : \Ext.C\ generic map (\g.1\ => 4) port map (\p.o\ => s);
  process begin
    wait for 1 ns;
    if s = 5 then report "PASS"; else report "FAIL" severity error; end if;
    wait;
  end process;
end architecture;


-- ==== k3_component_formal_order ====
-- IEEE 1076-2019 7.3.3, 6.5.7: the default binding associates each local
-- generic and local port with the entity's formal of the same simple name,
-- whatever their order: the component lists its generics and ports in
-- another order than the entity, and positional maps of the instantiation
-- follow the component's order.
entity k3_cfo_leaf is
  generic (OFFSET : integer := 0; SCALE : integer := 1);
  port (a : in integer; b : in integer; y : out integer);
end entity;

architecture rtl of k3_cfo_leaf is
begin
  y <= (a - b) * SCALE + OFFSET;
end architecture;

entity k3_component_formal_order is
end entity;

architecture sim of k3_component_formal_order is
  component k3_cfo_leaf is
    generic (SCALE : integer := 1; OFFSET : integer := 0);
    port (y : out integer; b : in integer; a : in integer);
  end component;
  signal result : integer;
  signal minuend : integer := 7;
  signal subtrahend : integer := 2;
begin
  u : component k3_cfo_leaf
    generic map (3, 100)
    port map (result, subtrahend, minuend);

  check : process
  begin
    wait for 1 ns;
    assert result = 115
      report "FAIL: formals paired by position, not by name: "
        & integer'image(result)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_component_binding_bitvector_generic_batch56 ====
-- An unconstrained BIT_VECTOR generic actual remains a packed vector value.
entity component_binding_bitvector_leaf_batch56 is
  generic (vector_value : bit_vector);
end entity;

architecture rtl of component_binding_bitvector_leaf_batch56 is
begin
  check : process
    type bit_vector_record_batch56 is record
      value : bit_vector(0 to 31);
    end record;
    variable local_value : bit_vector(0 to 31) := vector_value;
    variable record_value : bit_vector_record_batch56 :=
      (value => vector_value);
  begin
    wait for 1 ns;
    assert local_value = vector_value
      report "FAIL: unconstrained generic differs from constrained local"
      severity failure;
    assert record_value.value = vector_value
      report "FAIL: unconstrained generic differs from constrained record field"
      severity failure;
    assert vector_value /= B"0"
      report "FAIL: unequal bit_vector extents compared equal"
      severity failure;
    assert vector_value = B"0101_0010_1001_0101_0010_1010_0101_0100"
      report "FAIL: bit_vector generic actual changed during binding"
      severity failure;
    assert false report "PASS" severity note;
    wait;
  end process;
end architecture;

entity component_binding_bitvector_generic_batch56 is
  generic (C11 : bit_vector := B"0011");
end entity;

architecture sim of component_binding_bitvector_generic_batch56 is
  type bit_vector_record_default_batch56 is record
    value : bit_vector(0 to 3);
  end record;

  component bitvector_component_batch56 is
    generic (vector_value : bit_vector);
  end component;

  for instance : bitvector_component_batch56
    use entity work.component_binding_bitvector_leaf_batch56(rtl);
begin
  instance : bitvector_component_batch56
    generic map (B"0101_0010_1001_0101_0010_1010_0101_0100");

  check_default_generic : process
    variable local_default : bit_vector(0 to 3) := C11;
    variable record_default : bit_vector_record_default_batch56 :=
      (value => C11);
  begin
    assert C11 = B"0011"
      report "FAIL: top-level unconstrained generic default changed"
      severity failure;
    assert local_default = C11
      report "FAIL: default generic differs from constrained local"
      severity failure;
    assert record_default.value = C11
      report "FAIL: default generic differs from constrained record field"
      severity failure;
    assert C11 /= B"00011"
      report "FAIL: unequal default generic extents compared equal"
      severity failure;
    wait;
  end process;
end architecture;


-- ==== vhdl_component_binding_character_generic_batch56 ====
-- A character literal is a locally static scalar generic actual.
entity component_binding_character_leaf_batch56 is
  generic (character_value : character := 'a');
end entity;

architecture rtl of component_binding_character_leaf_batch56 is
begin
  check : process
  begin
    wait for 1 ns;
    assert character_value = '$'
      report "FAIL: character generic binding changed the literal"
      severity error;
    assert false report "PASS" severity note;
    wait;
  end process;
end architecture;

entity component_binding_character_generic_batch56 is
end entity;

architecture sim of component_binding_character_generic_batch56 is
  component character_component_batch56 is
    generic (value : character);
  end component;

  for instance : character_component_batch56
    use entity work.component_binding_character_leaf_batch56(rtl)
      generic map (character_value => value);
begin
  instance : character_component_batch56
    generic map ('$');
end architecture;


-- ==== vhdl_component_binding_generic_dependent_default_batch56 ====
-- The later component generic default reads the earlier generic's value.
entity component_binding_generic_dependent_default_leaf_batch56 is
  generic (
    seed_value : integer := 0;
    doubled_value : integer := 0;
    enabled_value : boolean := false
  );
  port (
    seed_out : out integer;
    doubled_out : out integer;
    enabled_out : out boolean
  );
end entity;

architecture rtl of component_binding_generic_dependent_default_leaf_batch56 is
begin
  seed_out <= seed_value;
  doubled_out <= doubled_value;
  enabled_out <= enabled_value;
end architecture;

entity component_binding_generic_dependent_default_batch56 is
end entity;

architecture sim of component_binding_generic_dependent_default_batch56 is
  component dependent_generic_component_batch56 is
    generic (
      seed : integer := 2;
      doubled : integer := seed + seed;
      enabled : boolean := true
    );
    port (
      seed_out : out integer;
      doubled_out : out integer;
      enabled_out : out boolean
    );
  end component;

  signal default_seed : integer := 0;
  signal default_doubled : integer := 0;
  signal default_enabled : boolean := false;
  signal override_seed : integer := 0;
  signal override_doubled : integer := 0;
  signal override_enabled : boolean := true;

  for default_instance : dependent_generic_component_batch56
    use entity work.component_binding_generic_dependent_default_leaf_batch56(rtl)
      generic map (
        seed_value => seed,
        doubled_value => doubled,
        enabled_value => enabled
      );
  for override_instance : dependent_generic_component_batch56
    use entity work.component_binding_generic_dependent_default_leaf_batch56(rtl)
      generic map (
        seed_value => seed,
        doubled_value => doubled,
        enabled_value => enabled
      );
begin
  default_instance : dependent_generic_component_batch56
    port map (default_seed, default_doubled, default_enabled);

  override_instance : dependent_generic_component_batch56
    generic map (seed => 5, enabled => false)
    port map (override_seed, override_doubled, override_enabled);

  check : process
  begin
    wait for 1 ns;
    assert default_seed = 2 and default_doubled = 4 and default_enabled
      report "FAIL: dependent defaults did not use declaration-order values"
      severity error;
    assert override_seed = 5 and override_doubled = 10
        and not override_enabled
      report "FAIL: explicit integer/Boolean component actuals were ignored"
      severity error;
    assert false report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== vhdl_component_binding_generic_overlay_batch56 ====
-- IEEE 1076-2008 5.2.1.2: a component binding indication's generic map
-- actual may use the component generic value, including its default.
entity component_binding_generic_overlay_leaf_batch56 is
  generic (g1 : integer := 9);
  port (value_out : out integer);
end entity;

architecture rtl of component_binding_generic_overlay_leaf_batch56 is
begin
  value_out <= g1;
end architecture;

entity component_binding_generic_overlay_batch56 is
end entity;

architecture sim of component_binding_generic_overlay_batch56 is
  component generic_binding_component_batch56 is
    generic (g1 : integer := 2);
    port (value_out : out integer);
  end component;

  signal default_value : integer := 0;
  signal explicit_value : integer := 0;

  for default_instance : generic_binding_component_batch56
    use entity work.component_binding_generic_overlay_leaf_batch56(rtl)
      generic map (g1 => g1 + g1);
  for explicit_instance : generic_binding_component_batch56
    use entity work.component_binding_generic_overlay_leaf_batch56(rtl)
      generic map (g1 => g1 + g1);
begin
  default_instance : generic_binding_component_batch56
    port map (default_value);
  explicit_instance : generic_binding_component_batch56
    generic map (g1 => 5)
    port map (explicit_value);

  check : process
  begin
    wait for 1 ns;
    assert default_value = 4
      report "FAIL: binding map did not use component generic default"
      severity error;
    assert explicit_value = 10
      report "FAIL: binding map ignored explicit component generic actual"
      severity error;
    assert false report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== vhdl_component_composite_generic_default_batch57 ====
-- A component's omitted generic association supplies its locally static
-- array-of-record default to the entity generic of the bound entity.
package component_default_array_types_batch57 is
  type info is record
    field_1 : integer;
    field_2 : real;
  end record;
  type stuff is array (integer range 1 to 2) of info;
end package;

use work.component_default_array_types_batch57.all;
entity composite_default_array_leaf_batch57 is
  generic (gB : stuff := ((99, 9.0), (88, 8.0)));
end entity;

use work.component_default_array_types_batch57.all;
architecture rtl of composite_default_array_leaf_batch57 is
begin
  verify_default : process
  begin
    assert gB(1).field_1 = 11 and gB(1).field_2 = 1.25
      and gB(2).field_1 = 22 and gB(2).field_2 = 2.5
      report "FAIL composite component generic default was not passed"
      severity failure;
    assert gB = ((11, 1.25), (22, 2.5))
      report "FAIL composite generic aggregate equality"
      severity failure;
    report "PASS" severity note;
    wait;
  end process;
end architecture;

entity component_composite_generic_default_batch57 is
end entity;

use work.component_default_array_types_batch57.all;
architecture sim of component_composite_generic_default_batch57 is
  component composite_default_array_leaf_batch57 is
    generic (gB : stuff := ((11, 1.25), (22, 2.5)));
  end component;
  for child : composite_default_array_leaf_batch57
    use entity work.composite_default_array_leaf_batch57(rtl);
begin
  child : composite_default_array_leaf_batch57;
end architecture;

-- ==== component_binding_one_base_type ====
-- IEEE 1076-2008 6.3, 7.3.3: a local and a formal of one base type associate
-- under the default binding, whatever subtype marks the component and the
-- entity write.
library ieee;
use ieee.std_logic_1164.all;

package component_binding_one_base_type_pk is
  subtype small is integer range 5 to 9;
  type color is (red, green, blue);
  subtype warm is color range red to green;
  subtype nibble is std_logic_vector(3 downto 0);
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.component_binding_one_base_type_pk.all;

entity component_binding_one_base_type_leaf is
  generic (gi : natural; gp : integer; gs : small; gt : time; gc : color;
           function f(x : integer) return natural);
  port (s : in std_ulogic; u : in std_logic; n : in integer; v : in nibble;
        c : in warm; q : out positive);
end entity;

architecture a of component_binding_one_base_type_leaf is
begin
  q <= 7;
  process
  begin
    wait for 1 ns;
    assert gi = 6 and gp = 7 and gs = 8 report "integer subtype generics" severity failure;
    assert gt = 3 ns report "time subtype generic" severity failure;
    assert gc = green report "enumeration subtype generic" severity failure;
    assert f(4) = 5 report "generic function of another subtype profile" severity failure;
    assert s = '1' and u = '0' report "std_logic and std_ulogic ports" severity failure;
    assert n = 6 report "integer subtype port" severity failure;
    assert v = "1010" report "std_logic_vector subtype port" severity failure;
    assert c = green report "enumeration subtype port" severity failure;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.component_binding_one_base_type_pk.all;

entity component_binding_one_base_type is
end entity;

architecture sim of component_binding_one_base_type is
  component component_binding_one_base_type_leaf is
    generic (gi : integer; gp : positive; gs : integer range 5 to 9;
             gt : delay_length; gc : warm;
             function f(x : natural) return integer);
    port (s : in std_logic; u : in std_ulogic; n : in natural;
          v : in std_logic_vector(3 downto 0); c : in color; q : out integer);
  end component;
  function successor(x : natural) return integer is
  begin
    return x + 1;
  end function;
  signal s : std_logic := '1';
  signal u : std_ulogic := '0';
  signal n : natural := 6;
  signal v : std_logic_vector(3 downto 0) := "1010";
  signal c : color := green;
  signal q : integer;
begin
  u0 : component_binding_one_base_type_leaf
    generic map (gi => 6, gp => 7, gs => 8, gt => 3 ns, gc => green, f => successor)
    port map (s => s, u => u, n => n, v => v, c => c, q => q);
  process
  begin
    wait for 2 ns;
    assert q = 7 report "out port of another integer subtype" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== component_binding_local_defaults_by_name ====
-- IEEE 1076-2008 7.3.3, 14.5.4: locals pair with the formals of their names,
-- so a local left open gives its own default to that formal, whatever the
-- order of the component's declarations.
entity component_binding_local_defaults_by_name_leaf is
  port (a, b, c : in integer := 90; which : in natural);
end entity;

architecture a of component_binding_local_defaults_by_name_leaf is
begin
  process
  begin
    wait for 1 ns;
    case which is
      when 1 =>
        assert a = 1 and b = 12 and c = 3
          report "default of an open local declared in another order" severity failure;
      when 2 =>
        assert a = 11 and b = 2 and c = 3
          report "default of a local left open by position" severity failure;
      when others =>
        assert a = 2 and b = 3 and c = 11
          report "default of an open local under a binding port map" severity failure;
    end case;
    wait;
  end process;
end architecture;

entity component_binding_local_defaults_by_name is
end entity;

architecture sim of component_binding_local_defaults_by_name is
  component component_binding_local_defaults_by_name_leaf is
    port (c : in integer := 13; a : in integer := 11; b : in integer := 12;
          which : in natural);
  end component;
  component other is
    port (a : in integer := 11; b : in integer := 12; c : in integer := 13;
          which : in natural);
  end component;
  for u3 : other use entity work.component_binding_local_defaults_by_name_leaf
    port map (a => b, b => c, c => a, which => which);
  signal sa : integer := 1;
  signal sb : integer := 2;
  signal sc : integer := 3;
begin
  u1 : component_binding_local_defaults_by_name_leaf
    port map (a => sa, c => sc, which => 1);
  u2 : component_binding_local_defaults_by_name_leaf
    port map (sc, open, sb, 2);
  u3 : other port map (b => sb, c => sc, which => 3);
  process
  begin
    wait for 2 ns;
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== component_binding_generic_map_ports ====
-- A binding with only a generic map: the ports have the default aspect
-- (IEEE 1076-2008 7.3.3), with the mapped generics' lengths, and a local
-- `out` may be the actual of a formal `buffer` (6.5.6.3).
package component_binding_generic_map_ports_pkg is
  type rows is array (natural range <>) of integer;
end package;

use work.component_binding_generic_map_ports_pkg.all;
entity component_binding_generic_map_ports_leaf is
  generic (n : positive := 8);
  port (x : in rows(0 to n - 1); i : in integer; q : buffer integer);
end entity;

architecture a of component_binding_generic_map_ports_leaf is
begin
  q <= x(n - 1) + i;
end architecture;

use work.component_binding_generic_map_ports_pkg.all;
entity component_binding_generic_map_ports is
end entity;

architecture sim of component_binding_generic_map_ports is
  component mapped is
    port (x : in rows(0 to 3); i : in integer; q : out integer);
  end component;
  component component_binding_generic_map_ports_leaf is
    generic (n : positive := 2);
    port (x : in rows(0 to n - 1); i : in integer; q : out integer);
  end component;
  for all : mapped use entity work.component_binding_generic_map_ports_leaf
    generic map (n => 4);
  signal x : rows(0 to 3) := (1, 2, 3, 40);
  signal i : integer := 5;
  signal q, r : integer;
begin
  u1 : mapped port map (x => x, i => i, q => q);
  u2 : component_binding_generic_map_ports_leaf
    generic map (n => 3) port map (x => x(0 to 2), i => i, q => r);
  process
  begin
    wait for 1 ns;
    assert q = 45 report "ports of a binding with only a generic map" severity failure;
    assert r = 8 report "port length by a generic, default binding" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_runtime_range_values ====
-- Values whose index range only run time gives (IEEE 1076-2008): a constant
-- of an open subtype takes the range of the slice that initializes it
-- (6.4.2.2, 8.5); a concatenation of converted formals starts at the index
-- subtype's 'LEFT with the length of both (9.2.5, 9.3.6).
-- A value known to be empty (a null slice through a function, 5.3.2.2, 8.5)
-- keeps its range as a generic's actual, relates by its length and adds
-- nothing to a concatenation.
entity bf_vhdl_runtime_range_values_generic is
  generic (g : bit_vector; l, r : integer);
end entity;
architecture sim of bf_vhdl_runtime_range_values_generic is
begin
  assert g'left = l and g'right = r and g'length = 0
    report "empty generic value: " & integer'image(g'left) & " " & integer'image(g'right)
    severity failure;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_runtime_range_values is
end entity;

architecture sim of bf_vhdl_runtime_range_values is
  type ints is array (integer range <>) of integer;
  type posbits is array (positive range <>) of bit;
  constant table : ints(9 downto 2) := (90, 80, 70, 60, 50, 40, 30, 20);
  constant ca : bit_vector(9 downto 4) := "101100";
  constant ia : integer_vector(9 downto 4) := (1, 2, 3, 4, 5, 6);
  function same(x : bit_vector) return bit_vector is begin return x; end function;
  function same(x : integer_vector) return integer_vector is begin return x; end function;
  function join(x, y : bit_vector) return posbits is
  begin
    return posbits(x) & posbits(y);
  end function;
  function join_constant(x, y : bit_vector) return posbits is
    constant r : posbits := posbits(x) & posbits(y);
  begin
    return r;
  end function;
begin
  converted : entity work.bf_vhdl_runtime_range_values_generic
    generic map (bit_vector(same(ca(6 downto 9))), 6, 9);
  inverted : entity work.bf_vhdl_runtime_range_values_generic
    generic map (not same(ca(5 downto 8)), 5, 8);
  qualified : entity work.bf_vhdl_runtime_range_values_generic
    generic map (same(bit_vector'(ca(4 downto 7))), 4, 7);
  process
    variable z : integer := 0;
    variable v : bit_vector(12 downto 10) := "100";
    variable w : bit_vector(4 to 6) := "110";
    variable target : posbits(1 to 6);
    constant none : bit_vector(6 downto 9) := (others => '1');
    constant behind_empty : integer_vector
      := integer_vector'(same(ia(6 downto 9)) & ia(8));
    constant behind_slice : integer_vector
      := integer_vector'(same(ia(7 downto 6)) & ia(4));
    impure function part return ints is
      constant q : ints := table(6 + z downto 4 + z);
    begin
      assert q'left = 6 + z and q'right = 4 + z report "constant of a slice: range" severity failure;
      return q;
    end function;
    impure function single return ints is
      constant q : ints := table(6 + z downto 6 + z);
    begin
      return q;
    end function;
    procedure expect(got : ints; l, r, first : integer) is
    begin
      assert got'left = l and got'right = r and got'length = l - r + 1
        and got(got'left) = first
        report "run-time slice returned: " & integer'image(got'left) & " "
          & integer'image(got'right) & " " & integer'image(got(got'left)) severity failure;
    end procedure;
    procedure expect_text(s : string; first : integer; text : string) is
      constant q : string := s(2 + z to 3 + z);
    begin
      assert q'left = first and q'right = first + 1 and q = text
        report "constant string of a run-time slice" severity failure;
    end procedure;
    procedure expect_joined(got : posbits; name : string) is
    begin
      assert got'left = 1 and got'right = 6 and got'ascending and got = "100110"
        report name & integer'image(got'left) & integer'image(got'right) severity failure;
    end procedure;
  begin
    for step in 0 to 1 loop
      z := step;
      expect(part, 6 + z, 4 + z, 60 + 10 * z);
      expect(single, 6 + z, 6 + z, 60 + 10 * z);
    end loop;
    z := 0;
    expect_text("abcdef", 2, "bc");
    z := 1;
    expect_text("abcdef", 3, "cd");
    expect_joined(join(v, w), "concatenation of conversions returned:");
    expect_joined(join_constant(v, w), "constant concatenation of conversions:");
    target := join(v, w);
    expect_joined(target, "assigned concatenation of conversions:");
    assert join(v, w)'length = 6 report "length of a returned concatenation" severity failure;
    assert not ("100" < same(ca)(none'range)) and same(ca)(none'range) < "100"
      and same(ca)(none'range) = none
      report "relation with an empty slice of a call" severity failure;
    assert behind_empty'left = 0 and behind_empty'length = 1 and behind_empty(0) = 2
      report "element behind an empty call" severity failure;
    assert behind_slice = (3, 4, 6)
      report "element behind the slice a call returns" severity failure;
    report "PASS";
    wait;
  end process;
  -- Values of calls whose elements are INTEGER, REAL or BOOLEAN.
  process
    type color is (red, green, blue);
    type colors is array (natural range <>) of color;
    variable calls : integer := 0;
    variable flags : boolean_vector(0 to 2) := (false, true, false);
    variable reals : real_vector(4 to 6) := (1.0, 2.0, 3.0);
    variable three : integer_vector(1 to 3);
    variable number : integer;
    constant pair : integer_vector := (1, 2);
    constant two_reals : real_vector := (1.0, 2.0);
    constant three_flags : boolean_vector := (true, false, true);
    constant no_colors : colors(11 downto 10) := (red, red);
    constant one_color : colors := no_colors(10 downto 10);
    function same(x : real_vector) return real_vector is begin return x; end function;
    function same(x : boolean_vector) return boolean_vector is begin return x; end function;
    function same(x : colors) return colors is begin return x; end function;
    impure function tick(k : integer) return integer is
    begin
      calls := calls + 1;
      return k;
    end function;
    function first(p : bit_vector; q : integer) return bit_vector is begin return p; end function;
    function first(p, q : integer) return integer is begin return p; end function;
    function len(x : bit_vector) return integer is begin return x'length; end function;
    procedure expect(name : string; got : integer_vector; l, r, last : integer) is
    begin
      assert got'left = l and got'right = r and got(got'right) = last
        report name & integer'image(got'left) & " " & integer'image(got'right) severity failure;
    end procedure;
    procedure expect(name : string; got : ints; l, r, last : integer) is
    begin
      assert got'left = l and got'right = r and got(got'right) = last
        report name & integer'image(got'left) & " " & integer'image(got'right) severity failure;
    end procedure;
    procedure expect(got : real_vector; l, r : integer; last : real) is
    begin
      assert got'left = l and got'right = r and got(got'right) = last
        report "REAL element behind a call" severity failure;
    end procedure;
    procedure expect(got : colors; l, r : integer; last : color) is
    begin
      assert got'left = l and got'right = r and got(got'right) = last
        report "MINIMUM of concatenations" severity failure;
    end procedure;
    procedure null_reals is
      constant empty : real_vector := same(reals(5 to 4));
      variable copy : empty'subtype := empty;
      variable declared : real_vector(8 to 7);
    begin
      assert copy'left = 5 and copy'right = 4 and copy'length = 0
        report "empty REAL_VECTOR of a constant's subtype" severity failure;
      assert declared'left = 8 and declared'length = 0
        report "empty REAL_VECTOR variable" severity failure;
    end procedure;
  begin
    expect("concatenation of a qualified call: ", integer_vector'(same(pair)) & pair, 0, 3, 2);
    three := integer_vector'(same(integer_vector'(1, 2, 3)));
    assert three = (1, 2, 3) report "qualified call assigned" severity failure;
    expect(same(two_reals) & 3.0, 0, 2, 3.0);
    flags := same(three_flags) or flags;
    assert flags = (true, true, true) report "logical operation of BOOLEAN_VECTOR" severity failure;
    expect(minimum(one_color & blue, green & same(no_colors)), 0, 1, blue);
    null_reals;
    expect("converted literal: ", ints(integer_vector'(5, 7, 2)), 0, 2, 2);
    expect("literal converted and back: ",
      integer_vector(ints(integer_vector'(5, 7, 2))), 0, 2, 2);
    number := len(first("101", tick(4)));
    assert calls = 1 and number = 3 report "call in an unread actual" severity failure;
    number := first(5, tick(4));
    assert calls = 2 and number = 5 report "call in an unread scalar's actual" severity failure;
    -- A loop's range is evaluated once, before the loop (10.10).
    number := 0;
    for k in first("101", tick(4))'range loop
      number := number + 1;
    end loop;
    assert calls = 3 and number = 3 report "call in a loop's range" severity failure;
    wait;
  end process;
  -- The index range of a package function's result is the one its body
  -- gives it (NUMERIC_STD and STD_LOGIC_1164, 16.7, 16.8): 1 to N for the
  -- strength strippers, N-1 downto 0 for the others, 0 downto 1 for
  -- NUMERIC_STD's null arrays NAU and NAS.
  process
    variable u : unsigned(2 to 5) := "0101";
    variable s : signed(5 downto 2) := "0101";
    variable none : unsigned(3 downto 4);
    type parts is record
      z : integer;
      digits : unsigned(9 downto 10);
    end record;
    variable part : parts := (7, "");
    variable l : std_logic_vector(5 downto 2) := "01HL";
    variable size : natural := 0;
    procedure expect(name : string; got : unsigned; l, r, n : integer) is
    begin
      assert got'left = l and got'right = r and got'length = n
        report name & integer'image(got'left) & " " & integer'image(got'right) severity failure;
    end procedure;
    procedure expect(name : string; got : signed; l, r, n : integer) is
    begin
      assert got'left = l and got'right = r and got'length = n
        report name & integer'image(got'left) & " " & integer'image(got'right) severity failure;
    end procedure;
    procedure expect(name : string; got : std_ulogic_vector; l, r, n : integer) is
    begin
      assert got'left = l and got'right = r and got'length = n
        report name & integer'image(got'left) & " " & integer'image(got'right) severity failure;
    end procedure;
  begin
    expect("TO_X01 of UNSIGNED ", to_x01(u), 1, 4, 4);
    expect("TO_UX01 of SIGNED ", to_ux01(s), 1, 4, 4);
    expect("TO_X01Z ", to_x01z(l), 1, 4, 4);
    expect("TO_01 of UNSIGNED ", to_01(u), 3, 0, 4);
    expect("RESIZE ", resize(s, 7), 6, 0, 7);
    expect("RESIZE to nothing ", resize(u, 0), 0, 1, 0);
    expect("TO_01 of nothing ", to_01(none), 0, 1, 0);
    expect("TO_X01 of nothing ", to_x01(none), 1, 0, 0);
    expect("SHIFT_LEFT of nothing ", shift_left(none, 1), 0, 1, 0);
    expect("SHIFT_LEFT ", shift_left(u, 1), 3, 0, 4);
    expect("a sum ", u + 1, 3, 0, 4);
    expect("a slice by a range ", u(l(4 downto 3)'reverse_range), 3, 4, 2);
    expect("a negation ", -s, 3, 0, 4);
    expect("an absolute value ", abs s, 3, 0, 4);
    assert unsigned(s sll 1) + u = 15 report "a converted shift in a sum" severity failure;
    assert (part.digits & u) + u = 10 report "a null record element in a sum" severity failure;
    wait;
  end process;
  -- The Synopsys packages' sums are N-1 downto 0 (STD_LOGIC_UNSIGNED), a sum
  -- with an integer has its vector's range; texts and extrema of calls.
  process
    use ieee.std_logic_unsigned."+";
    type named is record
      z : integer;
      name : string(6 downto 7);
    end record;
    variable l : std_logic_vector(1 to 4) := "0101";
    variable b : bit_vector(0 to 0) := "1";
    variable s : bit_vector(4 downto 4) := "0";
    variable nameless : named := (7, "");
    function twice(v : std_logic_vector) return std_logic_vector is begin return v + v; end function;
    function next_of(v : std_logic_vector) return std_logic_vector is begin return v + 1; end function;
    function ends(v : std_logic_vector) return integer is begin return v'left * 10 + v'right; end function;
    function last(v : std_logic_vector) return std_logic is begin return v(v'right); end function;
    function text(n : integer) return string is begin return string'('a' & 'b'); end function;
    impure function no_name return string is begin return nameless.name; end function;
    function backward(x : bit_vector) return bit_vector is
      variable r : bit_vector(x'reverse_range);
    begin
      r := x;
      return r;
    end function;
    function len(x : bit_vector) return integer is begin return x'length; end function;
  begin
    assert ends(twice(l)) = 30 and last(twice(l)) = '0'
      report "a returned sum of STD_LOGIC_VECTORs" severity failure;
    assert ends(l + l) = 30 report "a sum of STD_LOGIC_VECTORs" severity failure;
    assert ends(next_of(l)) = 14 report "a sum with an integer" severity failure;
    assert text(43)'length = 2 report "two characters returned" severity failure;
    assert no_name'length = 0 report "a null STRING element returned" severity failure;
    assert len(maximum(b xor backward(s), b)) = 1
      report "MAXIMUM of a logical operation with a call" severity failure;
    wait;
  end process;
  -- Array types declared with their own bounds, constants whose rows are open,
  -- and values qualified by or converted to arrays of integers and booleans.
  process
    use ieee.numeric_std.all;
    type four is array (0 to 3) of integer;
    type rows is array (natural range <>) of bit_vector;
    type flags is array (natural range <>) of boolean;
    type counts is array (natural range <>) of integer;
    subtype three is counts(4 to 6);
    constant k : rows(1 downto 0) := ("101", "011");
    variable j : integer := 1;
    variable q : four := (3, 4, 5, 6);
    variable i : counts(1 to 3) := (7, 8, 9);
    variable f : flags(2 downto 1) := (true, false);
    variable u : ieee.numeric_std.unsigned(2 to 6) := "01111";
    variable n : ieee.numeric_std.signed(2 to 6) := "01101";
    impure function sum(x : counts) return integer is
      variable r : integer := 0;
    begin
      for n in x'range loop
        r := r + n * x(n);
      end loop;
      return r;
    end function;
    function only(x : flags) return integer is
    begin
      for n in x'range loop
        if x(n) then return n; end if;
      end loop;
      return -1;
    end function;
  begin
    assert q(j to j + 1)'length = 2 and q(j + 1 to 3)'left = 2
      report "a slice of a type with its own bounds" severity failure;
    assert k(1)'left = 0 and k(0)'length = 3
      report "the bounds of a constant's rows" severity failure;
    assert sum(counts'(i)) = 50 report "an open qualified array of integers" severity failure;
    assert sum(three'(i(1 to 3))) = 122
      report "a constrained qualified array of integers" severity failure;
    assert sum(counts'(i) & 1) = 29 and sum(counts(integer_vector(i))) = 50
      report "a converted array of integers" severity failure;
    assert u(j + 3 to j + 5) + 1 = 0 and to_integer(5 - u(j + 3 to j + 5)) = 6
      report "a moving slice in a sum with an integer" severity failure;
    assert to_integer(n(j + 3 to j + 5) + 1) = -2 and u(j + 3 to j + 5) > 6
      report "a moving SIGNED slice in a sum with an integer" severity failure;
    assert unsigned'(u(j + 3 to j + 5)) + 1 = 0 and to_integer(signed(u(j + 3 to j + 5)) - 1) = -2
      report "a qualified and a converted moving slice in a sum" severity failure;
    assert only(flags'(f)) = 2 and only(flags(boolean_vector'(false, true))) = 1
      report "a converted array of booleans" severity failure;
    wait;
  end process;
  -- NUMERIC_STD_UNSIGNED's operators have the lengths of NUMERIC_STD's (16.8.6);
  -- a remainder has its right operand's length wherever it is used (16.8.5.3).
  process
    use ieee.numeric_std_unsigned.all;
    variable w : std_logic_vector(4 downto 0) := "01101";
    variable q : std_logic_vector(1 downto 0) := "11";
    variable o : unsigned(5 downto 0) := "101011";
    variable d : unsigned(1 downto 0) := "11";
    function text(x : std_logic_vector) return string is
    begin
      return integer'image(x'left) & " " & integer'image(x'right) & " " & to_string(x);
    end function;
    function text(x : unsigned) return string is
    begin
      return integer'image(x'left) & " " & integer'image(x'right) & " " & to_string(x);
    end function;
  begin
    assert text(w * q) = "6 0 0100111" report "a product: " & text(w * q) severity failure;
    assert text(w / q) = "4 0 00100" report "a quotient: " & text(w / q) severity failure;
    assert text(w mod q) = "1 0 01" report "a remainder: " & text(w mod q) severity failure;
    assert text(q rem w) = "4 0 00011" report "a longer remainder: " & text(q rem w) severity failure;
    assert text(w * 3) = "9 0 0000100111" report "a product with 3: " & text(w * 3) severity failure;
    assert text(w mod 4) = "4 0 00001" report "a remainder by 4: " & text(w mod 4) severity failure;
    -- Their relations compare numbers, whatever the lengths; FALSE for a null array.
    assert (w * q) > w and not (w < q) and q <= w and not (w(0 downto 1) < w)
      report "relations of vectors of unequal lengths" severity failure;
    assert to_string(rotate_right(unsigned'(o mod d), 0) & "10") = "0110"
      report "a qualified remainder rotated and joined" severity failure;
    assert to_string(unsigned'(o mod d) & "10") = "0110"
      report "a qualified remainder joined" severity failure;
    wait;
  end process;
  -- The range of a slice whose bounds only the run gives has the slice's
  -- direction (8.5); a loop evaluates its range once (10.10); the characters an
  -- access value designates convert as an array (9.3.6).
  process
    type chars is array (positive range <>) of character;
    subtype five is string(3 to 7);
    type text is access five;
    variable j, calls, turns : integer := 0;
    variable object : bit_vector(1 to 6) := "010001";
    variable falling : bit_vector(6 downto 1) := "010001";
    variable name : text := new five'("abcde");
    impure function tick(k : integer) return integer is
    begin
      calls := calls + 1;
      return k;
    end function;
    function first(x : chars) return integer is
    begin
      assert x'length = 5 and x(x'left) = 'a' and x(x'right) = 'e'
        report "the characters converted" severity failure;
      return x'left;
    end function;
    procedure sliced is
      variable up : bit_vector(object(j to 5)'range);
      variable turned : bit_vector(object(j to 5)'reverse_range);
      variable down : bit_vector(falling(5 downto j)'range);
      variable empty : bit_vector(object(j to 1)'range);
    begin
      up := object(j to 5);
      assert up'left = 2 and up'right = 5 and up = "1000" and up(2) = '1'
        report "the range of a rising slice" severity failure;
      assert turned'left = 5 and turned'right = 2 and not turned'ascending
        report "the reversed range of a slice" severity failure;
      assert down'left = 5 and down'right = 2 and not down'ascending
        report "the range of a falling slice" severity failure;
      assert empty'left = 2 and empty'right = 1 and empty'length = 0 and empty'ascending
        report "the range of an empty slice" severity failure;
    end procedure;
  begin
    j := 2;
    sliced;
    for k in tick(1) to j + 1 loop
      turns := turns + 1;
    end loop;
    assert calls = 1 and turns = 3 report "a call in one bound of a loop" severity failure;
    for k in j downto tick(1) loop
      turns := turns + 1;
    end loop;
    assert calls = 2 and turns = 5 report "a call in the other bound of a loop" severity failure;
    assert first(chars(name.all)) = 3 report "the range of converted characters" severity failure;
    wait;
  end process;
end architecture;
