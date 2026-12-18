-- fsim: top=bf_vhdl_concatenation_index_subtype_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A concatenation's result has the direction of the index subtype S of its
-- base type and S'LEFT as its left bound, whatever its operands' bounds;
-- when both operands are null it is the right operand (IEEE 1076-2008
-- 9.2.5 a, b). With an operand whose bounds are known only at run time (a
-- slice of an unconstrained formal) the result kept the left operand's
-- bounds: 2 to 7 for `f(2 to 4) & f(2 to 4)`, not 0 to 5.
-- xsim agrees; nvc 1.x rejects the concatenation of two null slices
-- ("missing choice for element 0") where 9.2.5 gives the right operand.
entity bf_vhdl_concatenation_index_subtype_bounds is
end entity;

architecture sim of bf_vhdl_concatenation_index_subtype_bounds is
  subtype down_index is integer range 10 downto 0;
  type down_bits is array (down_index range <>) of bit;
begin
  process
    variable errors : natural := 0;
    variable v8 : bit_vector(1 to 8) := "10110100";
    variable s8 : string(1 to 8) := "abcdefgh";
    variable d6 : down_bits(5 downto 0) := "101101";

    procedure check(what : string; left_got, right_got, left_want, right_want : integer) is
    begin
      if left_got /= left_want or right_got /= right_want then
        report what & ": got " & integer'image(left_got) & ","
          & integer'image(right_got) & ", expected " & integer'image(left_want)
          & "," & integer'image(right_want) severity error;
        errors := errors + 1;
      end if;
    end procedure;

    procedure bits(what : string; v : bit_vector; l, r : integer; want : bit_vector) is
    begin
      check(what, v'left, v'right, l, r);
      if v /= want then
        report what & ": got " & to_string(v) & ", expected " & to_string(want)
          severity error;
        errors := errors + 1;
      end if;
    end procedure;

    procedure text(what : string; v : string; l, r : integer; want : string) is
    begin
      check(what, v'left, v'right, l, r);
      if v /= want then
        report what & ": got " & v & ", expected " & want severity error;
        errors := errors + 1;
      end if;
    end procedure;

    procedure down(what : string; v : down_bits; l, r : integer) is
    begin
      check(what, v'left, v'right, l, r);
    end procedure;

    procedure of_formal(f : bit_vector; s : string; d : down_bits) is
    begin
      bits("slice & slice", f(2 to 4) & f(2 to 4), 0, 5, "011011");
      bits("slice & element", f(2 to 4) & '1', 0, 3, "0111");
      bits("element & slice", '1' & f(2 to 4), 0, 3, "1011");
      bits("null & slice", f(3 to 2) & f(2 to 4), 0, 2, "011");
      bits("slice & null", f(2 to 4) & f(3 to 2), 0, 2, "011");
      bits("three slices", f(2 to 3) & f(5 to 5) & f(7 to 8), 0, 4, "01000");
      bits("null & null", f(3 to 2) & f(5 to 4), 5, 4, "");
      text("string slices", s(2 to 4) & s(6 to 7), 1, 5, "bcdfg");
      down("descending index subtype", d(4 downto 2) & d(1 downto 0), 10, 6);
    end procedure;
  begin
    of_formal(v8, s8, d6);
    bits("static slices", v8(2 to 4) & v8(2 to 4), 0, 5, "011011");
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
