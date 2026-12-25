-- fsim: top=d8_numeric_std_eq_width(tb) top=d8_numeric_std_rem_width(test) top=m40_numeric_std_integer_operand_widths(a) top=unsigned_package_vectors(a) top=m45_numeric_dynamic_size(a) top=vhdl_numeric_std_function_result_shape_20261024(test) top=vhdl_numeric_std_size_conversion_bodyless_batch59(test) top=vhdl_numeric_std_user_to_signed_shadow_batch59(test) top=vhdl_object_subtype_attribute_mark(a) top=bf_vhdl_one_value_actual(sim) top=bf_vhdl_open_port_computed_actuals top=bf_vhdl_open_port_static_actuals top=bf_vhdl_open_rows_actuals top=e7_operators_2008(test) top=bf_others_assignment_constrained_target(t) top=bf_vhdl_out_formal_captured_range_initial_value(sim) top=bf_vhdl_out_formal_implicit_initial_value(sim) top=vhdl_out_port_partial_actual_driving_value_20261126(sim) top=vhdl_out_port_partial_actual_logic9_20261127(sim) top=vhdl_output_subelement_groups_nested_20261128(sim) top=vhdl_overloaded_operator_generic_batch57_cfg std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== d8_numeric_std_eq_width ====
-- IEEE 1076-2019 12.3, 16.8.5.3: NUMERIC_STD declares "=" and "/=" for
-- UNSIGNED and SIGNED (also against NATURAL / INTEGER); the declaration hides
-- the predefined array equality, so operands of different widths compare as
-- numbers instead of folding to FALSE.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity d8_numeric_std_eq_width is
end entity;

architecture tb of d8_numeric_std_eq_width is
begin
    process
        variable b : unsigned(7 downto 0) := to_unsigned(5, 8);
        variable n : natural := 5;
        variable z : unsigned(8 downto 0) := (others => '0');
        variable s : signed(7 downto 0) := to_signed(-3, 8);
        variable i : integer := -3;
        variable ok : boolean := true;
    begin
        assert b = 5 severity failure;
        assert 5 = b severity failure;
        assert b = n severity failure;
        assert not (b /= 5) severity failure;
        assert b = to_unsigned(5, 4) severity failure;
        assert z = to_unsigned(0, 4) severity failure;
        assert b /= 6 severity failure;
        assert s = -3 severity failure;
        assert -3 = s severity failure;
        assert s = i severity failure;
        assert s = to_signed(-3, 4) severity failure;
        assert not (s /= to_signed(-3, 16)) severity failure;
        assert s /= 3 severity failure;
        -- Values decided at run time, not folded at compile time.
        ok := ok and (b = n) and not (b /= n) and (s = i);
        n := 6;
        ok := ok and (b /= n) and not (b = n);
        assert ok severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== d8_numeric_std_rem_width ====
-- IEEE 1076-2008 16.8.5.3 (numeric_std): "/" of two UNSIGNED or SIGNED
-- values returns the length of its left operand, "rem" and "mod" the length
-- of their right operand, so the remainder of a ten bit value by a four bit
-- one is assigned to a four bit variable without a width mismatch.
library ieee;
use ieee.numeric_std.all;

entity d8_numeric_std_rem_width is
end entity;

architecture test of d8_numeric_std_rem_width is
begin
  process
    variable uns10, ures10 : unsigned(9 downto 0);
    variable uns4, ures4 : unsigned(3 downto 0);
    variable sgn10 : signed(9 downto 0);
    variable sgn4, sres4 : signed(3 downto 0);
  begin
    for i in 1 to 200 loop
      uns10 := to_unsigned(i, 10);
      for j in 1 to 15 loop
        uns4 := to_unsigned(j, 4);
        ures4 := uns10 rem uns4;
        assert to_integer(ures4) = i rem j severity failure;
        ures4 := uns10 mod uns4;
        assert to_integer(ures4) = i mod j severity failure;
        ures4 := uns4 / uns10;
        assert to_integer(ures4) = j / i severity failure;
        ures10 := uns10 rem j;
        assert to_integer(ures10) = i rem j severity failure;
        ures10 := i rem ("000000" & uns4);
        assert to_integer(ures10) = i rem j severity failure;
      end loop;
    end loop;
    sgn10 := to_signed(-77, 10);
    sgn4 := to_signed(5, 4);
    sres4 := sgn10 rem sgn4;
    assert to_integer(sres4) = (-77) rem 5 severity failure;
    sres4 := sgn10 mod sgn4;
    assert to_integer(sres4) = (-77) mod 5 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m40_numeric_std_integer_operand_widths ====
-- NUMERIC_STD arithmetic with one vector and one integer operand (IEEE
-- 1076-2008 16.8.5.3): "+" and "-" return a vector of L'LENGTH (or
-- R'LENGTH) elements, the integer converted to that length; "*" returns
-- 2*L'LENGTH elements of the integer truncated to L'LENGTH; "/", "rem"
-- and "mod" return the vector operand's length ("/"(INTEGER; SIGNED)
-- divides in MAXIMUM(SIGNED_NUM_BITS(L), R'LENGTH) bits, so -512 / -1
-- with a 10-bit divisor overflows to -512). The result is never as wide
-- as INTEGER.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity m40_numeric_std_integer_operand_widths is
  generic (gen : unsigned(2 downto 0) := "110"; ten : unsigned(3 downto 0) := "1010");
end;
architecture a of m40_numeric_std_integer_operand_widths is
  signal u : unsigned(3 downto 0) := "0101";
  signal s : signed(3 downto 0) := "0101";
  signal m : signed(3 downto 0) := "1000";
  signal w : unsigned(19 downto 0) := (others => '1');
  signal n1 : signed(9 downto 0) := (others => '1');
  signal p3 : signed(3 downto 0) := "0011";
  signal u8 : unsigned(7 downto 0) := "00000101";
  constant big : unsigned(7 downto 0) := x"C8";
  constant neg : signed(7 downto 0) := x"C8";
  constant six : unsigned(2 downto 0) := "110";
  constant six5 : unsigned(4 downto 0) := "00110";
  constant sum : unsigned := six + 1;
  alias sum_alias : unsigned is sum;
  constant long : signed(71 downto 0) := x"80_0000_0000_0000_0001";
  alias long_alias : signed(0 to 71) is long;
begin
  process
    variable ok : boolean := true;
    procedure check(name, got, want : string) is
    begin
      if got /= want then
        report name & " = " & got & ", expected " & want severity warning;
        ok := false;
      end if;
    end procedure;
  begin
    wait for 1 ns;
    check("u+2", to_string(u + 2), "0111");
    check("2+u", to_string(2 + u), "0111");
    check("u-2", to_string(u - 2), "0011");
    check("7-u", to_string(7 - u), "0010");
    check("u*2", to_string(u * 2), "00001010");
    check("u*17", to_string(u * 17), "00000101");
    check("u/2", to_string(u / 2), "0010");
    check("u rem 2", to_string(u rem 2), "0001");
    check("u mod 3", to_string(u mod 3), "0010");
    check("s+2", to_string(s + 2), "0111");
    check("2-s", to_string(2 - s), "1101");
    check("s*2", to_string(s * 2), "00001010");
    check("s/2", to_string(s / 2), "0010");
    check("m/(-1)", to_string(m / (-1)), "1000");
    check("(-512)/n1", to_string((-512) / n1), "1000000000");
    check("-(7/p3)", to_string(-(7 / p3)), "1110");
    check("7/m", to_string(7 / m), "0000");
    check("resize(u+15,8)", to_string(resize(u + 15, 8)), "00000100");
    check("resize(s+4,8)", to_string(resize(s + 4, 8)), "11111001");
    check("(u+12)=1", boolean'image((u + 12) = 1), "true");
    check("w+1", to_string(w + 1), "00000000000000000000");
    -- A constant whose leftmost element is '1' keeps its value where the
    -- operator needs more elements: UNSIGNED adds '0's, SIGNED its sign.
    check("big*5", to_string(big * 5), "0000001111101000");
    check("5*big", to_string(5 * big), "0000001111101000");
    check("big*u8", to_string(big * u8), "0000001111101000");
    check("big*big", to_string(big * big), "1001110001000000");
    check("big/5", to_string(big / 5), "00101000");
    check("big+9 bits", to_string(big + to_unsigned(1, 9)), "011001001");
    check("big=200", boolean'image(big = 200), "true");
    check("big=9 bits", boolean'image(big = to_unsigned(200, 9)), "true");
    check("neg*5", to_string(neg * 5), "1111111011101000");
    check("neg+9 bits", to_string(neg + to_signed(1, 9)), "111001001");
    check("six*5", to_string(six * 5), "011110");
    check("six/5", to_string(six / 5), "001");
    -- So does a generic, whose elements are never read as an integer.
    check("gen>=1", boolean'image(gen >= 1), "true");
    check("ten<=gen", boolean'image(ten <= gen), "false");
    check("gen=u8+1", boolean'image(gen = u8 + 1), "true");
    check("gen=6 in 4 bits", boolean'image(gen = to_unsigned(6, 4)), "true");
    check("gen/=six(5 bits)", boolean'image(gen /= six5), "false");
    check("ten*gen", to_string(ten * gen), "0111100");
    check("gen/4", to_string(gen / 4), "001");
    check("gen mod 7", to_string(gen mod 7), "110");
    check("u8+gen", to_string(u8 + gen), "00001011");
    -- An alias of a constant has the constant's value, whatever computes it
    -- and however long it is (6.6.2).
    check("alias of a sum", to_string(sum_alias + u8), "00001100");
    check("alias of 72 bits", to_string(long_alias(0 to 3)) & boolean'image(long_alias < 0), "1000true");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end;


-- ==== unsigned_package_vectors ====
-- NUMERIC_STD_UNSIGNED and NUMERIC_BIT_UNSIGNED (IEEE 1076-2008 16.8.5.1):
-- constants with a leading '1' next to longer operands, and slices whose
-- bounds only the run gives.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std_unsigned.all;
entity unsigned_package_vectors_std is
  generic (g : std_logic_vector(2 downto 0) := "111");
  port (ok : out boolean := true);
end;
architecture a of unsigned_package_vectors_std is
  constant c : std_logic_vector(2 downto 0) := "110";
  type table is array (0 to 1) of std_logic_vector(2 downto 0);
  constant t : table := ("001", "101");
  signal s : std_logic_vector(7 downto 0) := x"5a";
  signal one : std_logic_vector(0 downto 0) := "1";
  signal at : integer := 4;
begin
  process
    procedure check(what : string; got, want : string) is
    begin
      if got /= want then
        ok <= false;
        report what & " got " & got & " want " & want severity error;
      end if;
    end;
  begin
    check("s+c", to_string(s + c), "01100000");
    check("c*s", to_string(c * s), "01000011100");
    check("t(1)+s", to_string(t(1) + s), "01011111");
    check("s mod c", to_string(s mod c), "000");
    check("s>c", boolean'image(s > c), "true");
    check("g>=1", boolean'image(g >= 1), "true");
    check("s/g", to_string(s / g), "00001100");
    check("moving -", to_string(s(at + 2 downto 3) - 1), "1010");
    check("moving *", to_string(s(at downto 3) * s(at + 1 downto 3)), "01001");
    check("moving relation",
      boolean'image((one rem one) = std_logic_vector'(s(at downto 3))), "false");
    wait;
  end process;
end;
library ieee;
use ieee.numeric_bit_unsigned.all;
entity unsigned_package_vectors_bit is
  port (ok : out boolean := true);
end;
architecture a of unsigned_package_vectors_bit is
  constant c : bit_vector(2 downto 0) := "110";
  signal s : bit_vector(7 downto 0) := x"5a";
  signal at : integer := 4;
begin
  process
    procedure check(what : string; got, want : string) is
    begin
      if got /= want then
        ok <= false;
        report what & " got " & got & " want " & want severity error;
      end if;
    end;
  begin
    check("s+c", to_string(s + c), "01100000");
    check("moving mod", to_string(s mod s(at + 2 downto 3)), "0010");
    check("moving + 1", to_string(s(at downto 3) + 1), "00");
    wait;
  end process;
end;
library ieee;
use ieee.std_logic_1164.all;
entity unsigned_package_vectors is end;
architecture a of unsigned_package_vectors is
  signal ok_std, ok_bit : boolean;
begin
  s : entity work.unsigned_package_vectors_std generic map (g => "111") port map (ok_std);
  b : entity work.unsigned_package_vectors_bit port map (ok_bit);
  process
  begin
    wait for 1 ns;
    if ok_std and ok_bit then
      report "PASS";
    end if;
    wait;
  end process;
end;


-- ==== m45_numeric_dynamic_size ====
-- IEEE 1076-2008 16.8.5.3 (numeric_std): RESIZE's NEW_SIZE and TO_UNSIGNED's
-- and TO_SIGNED's SIZE are NATURAL, any expression; a size known only when
-- the call is evaluated gives the result NEW_SIZE-1 downto 0 then, checked
-- against its target at run time (10.6.2.1). F-K-V179: fsim rejected a size
-- that was not locally static (FSIM-ELAB-VHNUM-002). The sizes come from a
-- signal, so no tool folds them. Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m45_numeric_dynamic_size is
end entity;

architecture a of m45_numeric_dynamic_size is
  signal five : integer := 0;
begin
  five <= 5 after 1 ns;
  p : process
    variable a8 : unsigned(7 downto 0) := x"A5";
    variable s8 : signed(7 downto 0) := x"85";
    variable u8 : unsigned(7 downto 0);
    variable s4 : signed(3 downto 0);
    variable failures : natural := 0;
    procedure check(ok : boolean; what : string) is
    begin
      if not ok then
        report "mismatch " & what severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    wait for 2 ns;
    -- An unsigned operand extends with zeros.
    u8 := resize(a8(3 downto 0), five + 3);
    check(u8 = x"05", "resize unsigned");
    -- A signed operand keeps its sign bit and its low bits.
    s4 := resize(s8, five - 1);
    check(s4 = "1101", "resize signed");
    u8 := to_unsigned(200, five + 3);
    check(to_integer(u8) = 200, "to_unsigned");
    s4 := to_signed(-3, five - 1);
    check(to_integer(s4) = -3, "to_signed");
    -- A context of no fixed length takes the result's own length.
    check(to_integer(resize(a8, five)) = 5, "resize to integer");
    check(resize(a8, five)'length = 5, "resize length");
    check(to_signed(-1, five) = "11111", "to_signed equality");
    if failures = 0 then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture a;


-- ==== vhdl_numeric_std_function_result_shape_20261024 ====
-- A function returning NUMERIC_STD UNSIGNED or SIGNED has the shape of the
-- value it returns (IEEE 1076-2008 10.13), so a type conversion of its call
-- keeps the operand's length (9.3.6) rather than losing it.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity vhdl_numeric_std_function_result_shape_20261024 is
end entity;

architecture test of vhdl_numeric_std_function_result_shape_20261024 is
    function low_bits(width : integer) return unsigned is
        variable wide : unsigned(width downto 0) := to_unsigned(8, width + 1);
    begin
        return wide(width - 1 downto 0);
    end function;

    function low_signed(width : integer) return signed is
        variable wide : signed(width downto 0) := to_signed(-3, width + 1);
    begin
        return wide(width - 1 downto 0);
    end function;

    function slice_of(value : unsigned) return unsigned is
    begin
        return value(3 downto 0);
    end function;

    -- A pass through a second function keeps the result shape.
    function relay(width : integer) return unsigned is
    begin
        return low_bits(width);
    end function;

    function gf_pow_like(exponent : integer; width : integer; poly : integer)
        return std_logic_vector is
        variable value : unsigned(width downto 0) := to_unsigned(1, width + 1);
    begin
        for step in 0 to exponent - 1 loop
            value := value sll 1;
            if value(width) = '1' then
                value := value xor to_unsigned(poly, width + 1);
            end if;
        end loop;
        return std_logic_vector(value(width - 1 downto 0));
    end function;

    constant POW3 : std_logic_vector(3 downto 0) := gf_pow_like(3, 4, 16#13#);
    constant POW14 : std_logic_vector(3 downto 0) := gf_pow_like(14, 4, 16#13#);
begin
    check : process
        variable wide_value : unsigned(4 downto 0) := to_unsigned(24, 5);
        variable as_vector : std_logic_vector(3 downto 0);
        variable as_signed : std_logic_vector(3 downto 0);
    begin
        as_vector := std_logic_vector(low_bits(4));
        assert as_vector = "1000"
            report "conversion of an UNSIGNED slice result lost its length"
            severity failure;

        as_vector := std_logic_vector(relay(4));
        assert as_vector = "1000"
            report "conversion of a relayed UNSIGNED result lost its length"
            severity failure;

        as_signed := std_logic_vector(low_signed(4));
        assert as_signed = "1101"
            report "conversion of a SIGNED slice result lost its length"
            severity failure;

        as_vector := std_logic_vector(slice_of(wide_value));
        assert as_vector = "1000"
            report "conversion of a slice of an UNSIGNED formal lost its length"
            severity failure;

        assert POW3 = "1000"
            report "alpha**3 in GF(16) was not computed"
            severity failure;
        assert POW14 = "1001"
            report "alpha**14 in GF(16) was not computed"
            severity failure;

        report "PASS" severity note;
        wait;
    end process;
end architecture;


-- ==== vhdl_numeric_std_size_conversion_bodyless_batch59 ====
-- Control: exact numeric_std import with omitted callable bodies; signed
-- universal-integer literals use the compiler-owned package contract.
entity vhdl_numeric_std_size_conversion_bodyless_batch59 is
end entity;

library ieee;
use ieee.numeric_std.all;

architecture test of vhdl_numeric_std_size_conversion_bodyless_batch59 is
    constant unsigned_value : integer := 42;
    constant vector_width : positive := 8;
    constant unsigned_bits : unsigned(vector_width - 1 downto 0) :=
        to_unsigned(unsigned_value, vector_width);
    constant signed_bits : signed(7 downto 0) := to_signed(-1, 8);
begin
    check: process
    begin
        assert unsigned_bits = "00101010"
            report "typed unsigned value or named width changed"
            severity failure;
        assert signed_bits = "11111111"
            report "bodyless standard to_signed literal was not folded"
            severity failure;
        report "PASS" severity note;
        wait;
    end process;
end architecture;


-- ==== vhdl_numeric_std_user_to_signed_shadow_batch59 ====
-- Control: a local homograph named to_signed keeps its own value semantics.
entity vhdl_numeric_std_user_to_signed_shadow_batch59 is
end entity;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

architecture test of vhdl_numeric_std_user_to_signed_shadow_batch59 is
    function to_signed(value : integer; size : natural) return signed is
        variable result_value : signed(size - 1 downto 0);
    begin
        result_value := (others => '0');
        return result_value;
    end function;
    constant shadowed_value : signed(7 downto 0) := to_signed(1, 8);
begin
    check: process
    begin
        assert shadowed_value = "00000000"
            report "local to_signed homograph was replaced by numeric_std"
            severity failure;
        report "PASS" severity note;
        wait;
    end process;
end architecture;


-- ==== vhdl_object_subtype_attribute_mark ====
-- IEEE 1076-2008 16.2.2: O'SUBTYPE of an object O is the fully constrained
-- subtype of O, and may be used as a type mark (6.3); an alias of a type is
-- a type mark too (6.6.3). Objects themselves are no type marks (6.3).
package vhdl_object_subtype_attribute_mark_p is
  constant c : integer range 0 to 9 := 1;
  alias int_t is integer;
end package;

use work.vhdl_object_subtype_attribute_mark_p.all;
entity vhdl_object_subtype_attribute_mark is
end entity;

architecture a of vhdl_object_subtype_attribute_mark is
  signal s : bit_vector(3 downto 0) := "1010";
  subtype cs is work.vhdl_object_subtype_attribute_mark_p.c'subtype;
  subtype ss is s'subtype;
begin
  process
    variable v : ss;
    variable w : cs := 9;
    variable i : int_t := -5;
  begin
    v := s;
    assert v'length = 4 and v'left = 3 and v = "1010" severity failure;
    assert cs'high = 9 and cs'low = 0 and w = 9 severity failure;
    assert i = -5 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_one_value_actual ====
-- IEEE 1076-2008 5.2.2.1, 4.2.2.2: a value of an enumeration type with one
-- literal (UVVM's t_void, used for dummy parameters) passed to a procedure
-- in a process that waits on a clock: the formal holds the one literal,
-- and the process around the calls keeps its own values (the kernel
-- compiles such a process: the actual carries no bits).
entity bf_vhdl_one_value_actual is
end entity;

architecture sim of bf_vhdl_one_value_actual is
  type t_void is (VOID);
  signal clk : bit := '0';
  signal done : boolean := false;

  procedure await_start(constant dummy : in t_void; variable seen : inout natural) is
  begin
    if dummy = VOID and t_void'pos(dummy) = 0 and dummy = t_void'left then
      seen := seen + 1;
    end if;
  end procedure;

  function count_void(constant dummy : t_void; base : integer) return integer is
  begin
    if dummy = VOID then
      return base + 1;
    end if;
    return base - 1000;
  end function;
begin
  clk <= not clk after 5 ns when not done;

  process
    variable seen : natural := 0;
    variable total : integer := 0;
    variable cycles : natural := 0;
  begin
    for i in 1 to 40 loop
      await_start(VOID, seen);
      total := count_void(VOID, total);
      wait until clk = '1';
      cycles := cycles + 1;
    end loop;
    if seen = 40 and total = 40 and cycles = 40 then
      report "PASS";
    else
      report "FAIL seen=" & integer'image(seen) & " total=" & integer'image(total)
        & " cycles=" & integer'image(cycles);
    end if;
    done <= true;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_open_port_computed_actuals ====
-- An unconstrained input port associated with an operator on the result of a
-- function (IEEE 1076-2008 6.5.6.3): the port has the index range of the
-- value the operator gives (9.2.2, 9.2.5).
package bf_vhdl_open_port_computed_actuals_pkg is
  function letters(first : natural) return string;
  function bits(last : natural) return bit_vector;
end package;

package body bf_vhdl_open_port_computed_actuals_pkg is
  function letters(first : natural) return string is
    variable result : string(first to first + 2) := "xyz";
  begin
    return result;
  end function;

  function bits(last : natural) return bit_vector is
    variable result : bit_vector(last + 2 downto last) := "110";
  begin
    return result;
  end function;
end package body;

entity bf_vhdl_open_port_computed_actuals_leaf is
  generic (
    text_left, text_right, bits_left, bits_right : integer;
    text_value : string;
    bit_value : bit_vector);
  port (text : in string; bits : in bit_vector);
end entity;

architecture rtl of bf_vhdl_open_port_computed_actuals_leaf is
begin
  process
  begin
    wait for 1 ns;
    assert text'left = text_left and text'right = text_right
      report "range of the text " & integer'image(text'left) & " "
        & integer'image(text'right) severity failure;
    assert text = text_value report "text " & text severity failure;
    assert bits'left = bits_left and bits'right = bits_right
      report "range of the vector " & integer'image(bits'left) & " "
        & integer'image(bits'right) severity failure;
    assert bits = bit_value report "vector " & to_string(bits) severity failure;
    wait;
  end process;
end architecture;

use work.bf_vhdl_open_port_computed_actuals_pkg.all;

entity bf_vhdl_open_port_computed_actuals is end entity;

architecture test of bf_vhdl_open_port_computed_actuals is
  constant joined : string := letters(4) & "q";
begin
  concatenated : entity work.bf_vhdl_open_port_computed_actuals_leaf
    generic map (1, 4, 0, 3, "xyzq", "1101")
    port map (letters(4) & "q", bits(4) & '1');

  masked : entity work.bf_vhdl_open_port_computed_actuals_leaf
    generic map (1, 4, 6, 4, "xyzq", "010")
    port map (joined, bits(4) and "011");

  inverted : entity work.bf_vhdl_open_port_computed_actuals_leaf
    generic map (4, 6, 6, 4, "xyz", "001")
    port map (letters(4), not bits(4));

  process
  begin
    wait for 2 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_open_port_static_actuals ====
-- An unconstrained port has the index range of its globally static actual: the value a function
-- returns, an expression of such values, or a constant whose own subtype is unconstrained
-- (IEEE 1076-2008 5.3.2.2, 6.5.6.3).
package bf_vhdl_open_port_static_actuals_pkg is
  function letters(first : natural) return string;
  function bits(last : natural) return bit_vector;
  function numbers(first : natural) return integer_vector;
end package;

package body bf_vhdl_open_port_static_actuals_pkg is
  function letters(first : natural) return string is
    variable result : string(first to first + 2) := "xyz";
  begin
    return result;
  end function;

  function bits(last : natural) return bit_vector is
    variable result : bit_vector(last + 2 downto last) := "110";
  begin
    return result;
  end function;

  function numbers(first : natural) return integer_vector is
    variable result : integer_vector(first to first + 2) := (7, 8, 9);
  begin
    return result;
  end function;
end package body;

entity bf_vhdl_open_port_static_actuals_leaf is
  generic (low, high : natural; text_value : string; bit_value : bit_vector; last_number : integer);
  port (text : in string; bits : in bit_vector; numbers : in integer_vector);
end entity;

architecture test of bf_vhdl_open_port_static_actuals_leaf is
begin
  process
  begin
    assert text'left = low and text'right = high report "range of the string" severity failure;
    assert text = text_value report "string " & text severity failure;
    assert bits'left = high and bits'right = low and not bits'ascending
      report "range of the vector " & integer'image(bits'left) severity failure;
    assert bits = bit_value report "vector " & to_string(bits) severity failure;
    assert numbers'left = low and numbers'right = high report "range of the numbers" severity failure;
    assert numbers(numbers'right) = last_number report "numbers" severity failure;
    wait;
  end process;
end architecture;

use work.bf_vhdl_open_port_static_actuals_pkg.all;

entity bf_vhdl_open_port_static_actuals is
end entity;

architecture test of bf_vhdl_open_port_static_actuals is
  constant text : string := letters(5);
  constant vector : bit_vector := bits(5);
  constant list : integer_vector := numbers(5);
begin
  called : entity work.bf_vhdl_open_port_static_actuals_leaf
    generic map (4, 6, "xyz", "110", 9)
    port map (letters(4), bits(4), numbers(4));

  named : entity work.bf_vhdl_open_port_static_actuals_leaf
    generic map (5, 7, "xyz", "110", 9)
    port map (text, vector, list);

  computed : entity work.bf_vhdl_open_port_static_actuals_leaf
    generic map (4, 6, "xyz", "010", 9)
    port map (letters(4), bits(4) and "011", numbers(4));

  process
  begin
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_open_rows_actuals ====
-- IEEE 1076-2008 5.3.2.2, 6.5.2, 9.3.3.3: an aggregate of rows, positional or named, as the actual of a formal whose
-- index range and element index ranges are all open gives the formal both.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_open_rows_actuals is
end entity;

architecture sim of bf_vhdl_open_rows_actuals is
  type real_rows is array (natural range <>) of real_vector;
  type int_rows is array (natural range <>) of integer_vector;
  type words is array (natural range <>) of unsigned;
  type word_rows is array (natural range <>) of words;

  function hit(v : real; r : real_rows) return integer is
  begin
    for i in r'range loop
      if v >= r(i)(0) and v <= r(i)(1) then
        return i;
      end if;
    end loop;
    return -1;
  end function;

  function hit(v : integer; r : int_rows) return integer is
  begin
    for i in r'range loop
      if v >= r(i)(0) and v <= r(i)(1) then
        return i;
      end if;
    end loop;
    return -1;
  end function;

  function hit(v : unsigned; r : word_rows) return integer is
  begin
    for i in r'range loop
      if v >= r(i)(0) and v <= r(i)(1) then
        return i;
      end if;
    end loop;
    return -1;
  end function;

  procedure check(got, want : integer) is
  begin
    assert got = want report "got " & integer'image(got) & ", expected " & integer'image(want) severity failure;
  end procedure;
begin
  process
    variable lo : unsigned(127 downto 0) := x"0F000000000000000000000000000000";
    variable hi : unsigned(127 downto 0) := x"0F000000000000000000000000000008";
  begin
    check(hit(8.5, ((-5.7, -5.2), (-1.0, 1.0), (8.0, 9.0))), 2);
    check(hit(0.5, ((-5.7, -5.2), (-1.0, 1.0))), 1);
    check(hit(0.5, (0 => (0.0, 1.0))), 0);
    check(hit(8, ((-5, -4), (-1, 1), (8, 9))), 2);
    check(hit(8, (3 => (7, 9))), 3);
    check(hit(lo + 1, (0 => (lo, hi))), 0);
    check(hit(lo + 12, ((lo, hi), (hi, hi + 8))), 1);
    check(hit(lo + 99, ((lo, hi), (hi, hi + 8))), -1);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e7_operators_2008 ====
-- IEEE 1076-2019 9.2.2, 9.2.3, 9.2.4, 9.2.9: the operators VHDL-2008 added
-- or extended, with constant and signal operands: the matching relational
-- operators ?= ?/= ?< ?<= ?> ?>= on BIT, STD_ULOGIC and their vectors, the
-- condition operator ?? (explicit, and implicit in a condition), the unary
-- logical reduction operators on BIT_VECTOR, BOOLEAN_VECTOR and
-- STD_ULOGIC_VECTOR, and the shift and rotate operators on BIT_VECTOR and
-- BOOLEAN_VECTOR. Values verified on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;

entity e7_operators_2008 is
end entity;

architecture test of e7_operators_2008 is
    constant cb : bit_vector(3 downto 0) := "1011";
    constant cv : boolean_vector(0 to 3) := (true, false, false, true);
    constant k_match : bit := '0' ?< '1';
    constant k_and : bit := and cb;
    constant k_xor : boolean := xor cv;
    constant k_sll : bit_vector(3 downto 0) := cb sll 1;
    constant k_sra : bit_vector(3 downto 0) := cb sra 1;
    constant k_rol : boolean_vector(0 to 3) := cv rol 1;
    constant k_cond : boolean := ?? bit'('1');
    signal sb : bit_vector(3 downto 0) := "1011";
    signal sv : boolean_vector(0 to 3) := (true, false, false, true);
    signal su : std_ulogic_vector(3 downto 0) := "1H0L";
    signal s1 : std_ulogic := 'H';
    signal sx : std_ulogic := 'X';
    signal sbit : bit := '1';
begin
    process
        variable hits : natural := 0;
    begin
        wait for 1 ns;
        -- Matching relational operators on BIT (9.2.3).
        assert ('1' ?= sbit) = '1' report "bit ?=" severity failure;
        assert ('0' ?/= sbit) = '1' report "bit ?/=" severity failure;
        assert ('0' ?< sbit) = '1' report "bit ?<" severity failure;
        assert (sbit ?<= '1') = '1' report "bit ?<=" severity failure;
        assert (sbit ?> '0') = '1' report "bit ?>" severity failure;
        assert ('0' ?>= sbit) = '0' report "bit ?>=" severity failure;
        assert k_match = '1' report "constant bit ?<" severity failure;
        -- On STD_ULOGIC: H matches 1, '-' matches anything, X gives X.
        assert (s1 ?= '1') = '1' report "std_ulogic H ?= 1" severity failure;
        assert ('0' ?= '-') = '1' report "std_ulogic 0 ?= -" severity failure;
        assert (sx ?= '1') = 'X' report "std_ulogic X ?= 1" severity failure;
        assert ('L' ?< s1) = '1' report "std_ulogic L ?< H" severity failure;
        assert (s1 ?/= '0') = '1' report "std_ulogic H ?/= 0" severity failure;
        -- On vectors (?= and ?/= only).
        assert (su ?= "1100") = '1' report "vector ?=" severity failure;
        assert (su ?/= "1100") = '0' report "vector ?/=" severity failure;
        assert (su ?= "1101") = '0' report "vector ?= mismatch" severity failure;
        assert (sb ?= "1011") = '1' report "bit_vector ?=" severity failure;
        -- The condition operator, explicit and implicit (9.2.9).
        assert k_cond report "constant ?? '1'" severity failure;
        assert ?? s1 report "?? H" severity failure;
        assert not (?? sx) report "?? X" severity failure;
        assert not (?? bit'('0')) report "?? '0'" severity failure;
        if s1 then
            hits := hits + 1;
        end if;
        if sbit then
            hits := hits + 1;
        end if;
        assert hits = 2 report "implicit ?? in a condition" severity failure;
        -- Unary logical reduction operators (9.2.2).
        assert k_and = '0' report "constant and reduction" severity failure;
        assert (or sb) = '1' report "or reduction" severity failure;
        assert (xor sb) = '1' report "xor reduction" severity failure;
        assert (nand sb) = '1' report "nand reduction" severity failure;
        assert (nor sb) = '0' report "nor reduction" severity failure;
        assert (xnor sb) = '0' report "xnor reduction" severity failure;
        assert not k_xor report "constant boolean xor reduction" severity failure;
        assert (and sv) = false report "boolean and reduction" severity failure;
        assert (or sv) = true report "boolean or reduction" severity failure;
        assert (xnor sv) = true report "boolean xnor reduction" severity failure;
        assert (and su) = '0' report "std_ulogic and reduction" severity failure;
        assert (or su) = '1' report "std_ulogic or reduction" severity failure;
        assert (xor su) = '0' report "std_ulogic xor reduction" severity failure;
        -- Shift and rotate operators (9.2.4).
        assert k_sll = "0110" report "constant sll" severity failure;
        assert k_sra = "1101" report "constant sra" severity failure;
        assert (sb sll 1) = "0110" report "sll" severity failure;
        assert (sb srl 1) = "0101" report "srl" severity failure;
        assert (sb sla 1) = "0111" report "sla" severity failure;
        assert (sb sra 1) = "1101" report "sra" severity failure;
        assert (sb rol 1) = "0111" report "rol" severity failure;
        assert (sb ror 1) = "1101" report "ror" severity failure;
        assert (sb sll -1) = "0101" report "sll by -1" severity failure;
        assert k_rol = (false, false, true, true) report "constant boolean rol" severity failure;
        assert (sv sll 1) = (false, false, true, false) report "boolean sll" severity failure;
        assert (sv srl 1) = (false, true, false, false) report "boolean srl" severity failure;
        assert (sv sla 1) = (false, false, true, true) report "boolean sla" severity failure;
        assert (sv sra 1) = (true, true, false, false) report "boolean sra" severity failure;
        assert (sv ror 1) = (true, true, false, false) report "boolean ror" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== bf_others_assignment_constrained_target ====
-- IEEE 1076-2019 9.3.3.3 e): an array aggregate with an others choice is the
-- value of an assignment whose target is of a fully constrained array subtype
-- (a formal declared constrained, a variable) or is a slice name, such as
-- x(x'range) of an unconstrained formal x.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
entity bf_others_assignment_constrained_target is
end entity;
architecture t of bf_others_assignment_constrained_target is
  signal s : std_logic_vector(3 downto 0);
  signal c : std_logic_vector(1 downto 0);
  procedure fill(signal x : out std_logic_vector; variable v : inout bit_vector) is
  begin
    x(x'range) <= (others => '1');
    v(v'range) := (others => '1');
  end procedure;
  procedure fill_c(signal x : out std_logic_vector(1 downto 0)) is
  begin
    x <= (others => '0');
  end procedure;
begin
  process
    variable w : bit_vector(0 to 2) := "000";
  begin
    fill(s, w);
    fill_c(c);
    wait for 1 ns;
    assert s = "1111" and w = "111" and c = "00" report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_out_formal_captured_range_initial_value ====
-- An out variable formal the procedure does not assign copies back its
-- subtype's leftmost value (IEEE 1076-2008 14.6 b) 5), 6.4.2.3, 4.2.2.1),
-- also when that subtype's range is known only when the procedure's
-- declaration is elaborated (14.4.2): a named subtype of the enclosing
-- function, an anonymous range of the formal, and 'RANGE/'REVERSE_RANGE of
-- the enclosing function's array formal.
entity bf_vhdl_out_formal_captured_range_initial_value is
end entity;

architecture sim of bf_vhdl_out_formal_captured_range_initial_value is
  type iv is array (natural range <>) of integer;

  function named(a, b : integer) return integer is
    subtype loc is integer range a to b;
    variable v : loc := b;
    variable w : integer range b downto a := a;
    procedure q(n : integer; o : out loc; z : out integer range b downto a) is
    begin
      if n = 1 then o := b; z := a; end if;
    end procedure;
  begin
    q(1, v, w);
    assert v = b and w = a report "assigned out formals" severity failure;
    v := b; w := a;
    q(0, v, w);
    return v * 1000 + w;
  end function;

  function ranged(v : iv) return integer is
    variable x : integer range v'range := v'right;
    variable z : integer range v'reverse_range := v'right;
    procedure q(n : integer; o : out integer range v'range; p : out integer range v'reverse_range) is
    begin
      if n = 1 then o := v'right; p := v'left; end if;
    end procedure;
  begin
    q(0, x, z);
    return x * 1000 + z;
  end function;
begin
  process
    variable a : iv(4 to 7);
    variable b : iv(12 downto 10);
    variable r : integer;
  begin
    wait for 1 ns;
    r := named(3, 8);
    assert r = 3008 report "named(3, 8) = " & integer'image(r) severity failure;
    r := named(-7, -2);
    assert r = -7000 + (-2) report "named(-7, -2) = " & integer'image(r) severity failure;
    r := ranged(a);
    assert r = 4007 report "ranged(4 to 7) = " & integer'image(r) severity failure;
    r := ranged(b);
    assert r = 12010 report "ranged(12 downto 10) = " & integer'image(r) severity failure;
    report "PASS";
    wait;
  end process;

  -- A process variable read when the process's declarations are
  -- elaborated (a signal there would be FSIM-VHDL-ELAB-001, 14.4.1).
  variable_bound : process
    variable top_bound : integer := 9;
    variable o : integer := 0;
    procedure q(n : integer; f : out integer range top_bound downto 1) is
    begin
      if n = 1 then f := 1; end if;
    end procedure;
  begin
    q(0, o);
    assert o = 9 report "variable-bound out formal = " & integer'image(o) severity failure;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_out_formal_implicit_initial_value ====
-- A scalar out variable formal passes by copy and starts at its implicit
-- initial value, its subtype's leftmost value (IEEE 1076-2008 4.2.2.1,
-- 14.6 b) 5), 6.4.2.3): a procedure that assigns nothing to it copies
-- T'LEFT back to the actual (integer'low, the left bound of a range or
-- enumeration subtype, 'X' for X01, 'U' for std_ulogic, NUL, time'low).
library ieee; use ieee.std_logic_1164.all;
entity bf_vhdl_out_formal_implicit_initial_value is end;
architecture sim of bf_vhdl_out_formal_implicit_initial_value is
  subtype small is integer range 3 to 9;
  subtype down is integer range 9 downto 4;
  type state is (s_a, s_b, s_c);
  subtype late is state range s_b to s_c;
  subtype half is real range 0.5 to 2.0;
  procedure p(n : in integer; o1 : out integer; o2 : out small; o3 : out boolean;
              o4 : out character; o5 : out late; o6 : out X01; o7 : out std_ulogic;
              o8 : out half; o9 : out down; o10 : out time) is
  begin
    if n = 1 then
      o1 := 7; o2 := 5; o3 := true; o4 := 'q'; o5 := s_c; o6 := '1'; o7 := '0'; o8 := 1.5; o9 := 6; o10 := 3 ns;
    end if;
  end procedure;
begin
  process
    variable o1 : integer := 42; variable o2 : small := 4; variable o3 : boolean := true;
    variable o4 : character := 'z'; variable o5 : late := s_c; variable o6 : X01 := '1';
    variable o7 : std_ulogic := '1'; variable o8 : half := 1.0; variable o9 : down := 5;
    variable o10 : time := 7 ns;
  begin
    p(1, o1, o2, o3, o4, o5, o6, o7, o8, o9, o10);
    assert o1 = 7 and o2 = 5 and o3 and o4 = 'q' and o5 = s_c and o6 = '1' and o7 = '0'
      and o8 = 1.5 and o9 = 6 and o10 = 3 ns report "assigned out formals" severity failure;
    p(0, o1, o2, o3, o4, o5, o6, o7, o8, o9, o10);
    report integer'image(o1) & " " & integer'image(o2) & " " & boolean'image(o3) & " "
      & integer'image(character'pos(o4)) & " " & state'image(o5) & " " & std_ulogic'image(o6) & " "
      & std_ulogic'image(o7) & " " & real'image(o8) & " " & integer'image(o9) & " " & time'image(o10);
    assert o1 = integer'low and o2 = 3 and not o3 and o4 = nul and o5 = s_b and o6 = 'X' and o7 = 'U'
      and o8 = 0.5 and o9 = 9 and o10 = time'low report "unassigned out formals" severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== vhdl_out_port_partial_actual_driving_value_20261126 ====
-- IEEE 1076-2008 6.5.7.1, 14.7.3.2, 14.7.5.2: an out port associated with a
-- slice, an element or a record element of an unresolved signal is the one
-- source of that subelement. Its driving value is the port's: at
-- initialization the port's default value (the initial value of its
-- driver, 14.7.2), not the actual's own initial value, and afterwards the
-- port's new value in the same simulation cycle as the port changes. The
-- subelements without a source keep the signal's initial value.
-- Verified on Vivado xsim 2025.2.1 (same values).
entity vopapdv_cell is
  port (o : out bit_vector(1 downto 0) := "10");
end entity;

architecture a of vopapdv_cell is
begin
end architecture;

entity vopapdv_bit is
  port (o : out bit := '1');
end entity;

architecture a of vopapdv_bit is
begin
end architecture;

entity vopapdv_driver is
  port (o : out bit_vector(1 downto 0) := "10");
end entity;

architecture a of vopapdv_driver is
begin
  process
  begin
    wait for 5 ns;
    o <= "01";
    wait on o;
    -- The actual's subelement takes the port's value in the same cycle.
    assert <<signal .vhdl_out_port_partial_actual_driving_value_20261126.s8 : bit_vector(3 downto 0)>> = "0100"
      report "FAIL: s8 does not follow its out port in the same cycle"
      severity failure;
    wait;
  end process;
end architecture;

entity vhdl_out_port_partial_actual_driving_value_20261126 is
end entity;

architecture sim of vhdl_out_port_partial_actual_driving_value_20261126 is
  type rec is record
    a : bit;
    b : bit_vector(1 downto 0);
  end record;
  signal s4 : bit_vector(3 downto 0) := "0000";
  signal s5 : bit_vector(3 downto 0) := "0000";
  signal s7 : rec := ('0', "00");
  signal s8 : bit_vector(3 downto 0) := "0000";
begin
  u4 : entity work.vopapdv_cell port map (o => s4(2 downto 1));
  u5 : entity work.vopapdv_bit port map (o => s5(2));
  u7 : entity work.vopapdv_cell port map (o => s7.b);
  u8 : entity work.vopapdv_driver port map (o => s8(3 downto 2));

  check : process
  begin
    assert s4 = "0100" and s5 = "0100" and s7.b = "10" and s7.a = '0'
      and s8 = "1000"
      report "FAIL: at initialization s4=" & to_string(s4) & " s5="
        & to_string(s5) & " s7.b=" & to_string(s7.b) & " s8="
        & to_string(s8)
      severity failure;
    wait on s8;
    assert now = 5 ns and s8 = "0100"
      report "FAIL: s8 changed at " & time'image(now) & " to "
        & to_string(s8)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_out_port_partial_actual_logic9_20261127 ====
-- IEEE 1076-2008 6.5.7.1, 14.7.3.2, 14.7.5.2, 16.7: an out port associated
-- with a slice or an element of an unresolved STD_ULOGIC_VECTOR, or with an
-- element of an INTEGER array, is the one source of that subelement. The
-- subelement takes the port's driving value at initialization and in the
-- same simulation cycle as the port changes, with all nine STD_ULOGIC values
-- ('H', 'W', 'L', 'Z' are not mapped to '0', '1' or 'X').
-- Verified on Vivado xsim 2025.2.1 (same values).
library ieee;
use ieee.std_logic_1164.all;
entity vopapl9_vec is
  port (o : out std_ulogic_vector(1 downto 0) := "1H");
end entity;

architecture a of vopapl9_vec is
begin
  process
  begin
    wait for 5 ns;
    o <= "Z0";
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vopapl9_bit is
  port (o : out std_ulogic := 'W');
end entity;

architecture a of vopapl9_bit is
begin
  process
  begin
    wait for 5 ns;
    o <= 'L';
    wait;
  end process;
end architecture;

entity vopapl9_int is
  port (o : out integer := 7);
end entity;

architecture a of vopapl9_int is
begin
  process
  begin
    wait for 5 ns;
    o <= 9;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vhdl_out_port_partial_actual_logic9_20261127 is
end entity;

architecture sim of vhdl_out_port_partial_actual_logic9_20261127 is
  type ia is array (0 to 2) of integer;
  signal s9 : std_ulogic_vector(3 downto 0) := "0000";
  signal s10 : std_ulogic_vector(3 downto 0) := "0000";
  signal s11 : ia := (1, 2, 3);
begin
  u9 : entity work.vopapl9_vec port map (o => s9(2 downto 1));
  u10 : entity work.vopapl9_bit port map (o => s10(3));
  u11 : entity work.vopapl9_int port map (o => s11(1));

  check : process
  begin
    assert s9 = "01H0" and s10 = "W000" and s11 = (1, 7, 3)
      report "FAIL: at initialization s9=" & to_string(s9) & " s10="
        & to_string(s10) & " s11(1)=" & integer'image(s11(1))
      severity failure;
    wait on s9;
    assert now = 5 ns and s9 = "0Z00" and s10 = "L000" and s11 = (1, 9, 3)
      report "FAIL: at " & time'image(now) & " s9=" & to_string(s9)
        & " s10=" & to_string(s10) & " s11(1)=" & integer'image(s11(1))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_output_subelement_groups_nested_20261128 ====
-- IEEE 1076-2019 6.5.7.1: an output formal of a record type may be
-- associated element by element, and an element that is itself a record
-- subelement by subelement (bo.n.x => yx, bo.n.y => yy). Each actual
-- receives its part of the formal's driving value; the element each
-- choice names is the one analysis stored for the association. The
-- associations are written out of declaration order (bo.v before bo.a,
-- bo.n.y before bo.n.x). A buffer formal grouped the same way reads back
-- its own value. Vivado xsim 2025.2.1 passes every check.
library ieee;
use ieee.std_logic_1164.all;
package vhdl_output_subelement_groups_nested_pkg is
  type inner_t is record
    x : integer;
    y : std_logic;
  end record;
  type rec_t is record
    a : integer;
    v : std_logic_vector(0 to 3);
    n : inner_t;
  end record;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_output_subelement_groups_nested_pkg.all;
entity vhdl_output_subelement_groups_nested_leaf is
  port (bi : in integer; bo : out rec_t; bb_port : buffer inner_t; bb : out integer);
end entity;
architecture a of vhdl_output_subelement_groups_nested_leaf is
begin
  bo.a <= bi * 3;
  bo.v <= "1011";
  bo.n.x <= bi + 100;
  bo.n.y <= '1';
  bb_port.x <= 41;
  bb_port.y <= '0';
  bb <= bb_port.x + 1;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_output_subelement_groups_nested_pkg.all;
entity vhdl_output_subelement_groups_nested_20261128 is
end entity;
architecture sim of vhdl_output_subelement_groups_nested_20261128 is
  signal xa : integer := 5;
  signal ya, yx, ba, bb : integer := 0;
  signal yv : std_logic_vector(0 to 3) := "0000";
  signal yy : std_logic := '0';
  signal byy : std_logic := 'U';
begin
  u : entity work.vhdl_output_subelement_groups_nested_leaf
    port map (bi => xa, bo.v => yv, bo.a => ya, bo.n.y => yy, bo.n.x => yx,
              bb_port.x => ba, bb_port.y => byy, bb => bb);
  process
  begin
    wait for 1 ns;
    assert ya = 15 report "FAIL: bo.a" severity failure;
    assert yv = "1011" report "FAIL: bo.v" severity failure;
    assert yx = 105 report "FAIL: bo.n.x" severity failure;
    assert yy = '1' report "FAIL: bo.n.y" severity failure;
    assert ba = 41 and byy = '0' report "FAIL: bb_port parts" severity failure;
    assert bb = 42 report "FAIL: buffer read" severity failure;
    report "ya=" & integer'image(ya) & " yv=" & to_string(yv) & " yx="
      & integer'image(yx) & " yy=" & std_logic'image(yy) & " ba="
      & integer'image(ba) & " bb=" & integer'image(bb);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_overloaded_operator_generic_batch57 ====
-- IEEE 1076 overload resolution selects the BIT_VECTOR operator from the
-- nominal types of its operands, even when a same-named STD_LOGIC_VECTOR
-- overload is visible.
library ieee;
use ieee.std_logic_1164.all;

package overloaded_operator_generic_batch57_pkg is
  function "+" (l, r : bit_vector) return bit_vector;
  function "+" (l, r : std_logic_vector) return std_logic_vector;
end package;

library ieee;
use ieee.std_logic_1164.all;
package body overloaded_operator_generic_batch57_pkg is
  function "+" (l, r : bit_vector) return bit_vector is
  begin
    return B"1111";
  end function;

  function "+" (l, r : std_logic_vector) return std_logic_vector is
  begin
    return l;
  end function;
end package body;

entity overloaded_operator_generic_batch57_leaf is
  generic (value : bit_vector(3 downto 0));
end entity;

architecture sim of overloaded_operator_generic_batch57_leaf is
begin
  verify : process
  begin
    assert value = B"1111"
      report "FAIL: BIT_VECTOR operator overload was not selected"
      severity failure;
    report "PASS" severity note;
    wait;
  end process;
end architecture;

use work.overloaded_operator_generic_batch57_pkg.all;
entity vhdl_overloaded_operator_generic_batch57 is
end entity;

architecture sim of vhdl_overloaded_operator_generic_batch57 is
  constant l : bit_vector(3 downto 0) := B"0100";
  constant c : bit_vector(3 downto 0) := B"1011";
  component overloaded_operator_generic_batch57_leaf is
    generic (value : bit_vector(3 downto 0));
  end component;
begin
  typed_child : overloaded_operator_generic_batch57_leaf;
  literal_child : overloaded_operator_generic_batch57_leaf;
end architecture;

use work.overloaded_operator_generic_batch57_pkg.all;
configuration vhdl_overloaded_operator_generic_batch57_cfg
  of vhdl_overloaded_operator_generic_batch57 is
  for sim
    for typed_child : overloaded_operator_generic_batch57_leaf
      use entity work.overloaded_operator_generic_batch57_leaf(sim)
        generic map (l + c);
    end for;
    for literal_child : overloaded_operator_generic_batch57_leaf
      use entity work.overloaded_operator_generic_batch57_leaf(sim)
        generic map (B"0100" + c);
    end for;
  end for;
end configuration;
