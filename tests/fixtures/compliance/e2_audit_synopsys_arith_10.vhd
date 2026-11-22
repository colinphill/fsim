-- fsim: top=e2_audit_synopsys_arith_10(t) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys STD_LOGIC_ARITH comparison operators (third_party/synopsys-ieee/std_logic_arith.vhdl, the body is the definition): 
-- all six operators with one UNSIGNED and one SIGNED operand: the UNSIGNED operand converts with CONV_SIGNED (zero extension) to max(Ll+1,Rl) / max(Ll,Rl+1) elements, then the signed compare.
-- CHANGED RESULT expected: the projected package rejects the relational operators (FSIM-ELAB-066).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_10 is end entity;

architecture t of e2_audit_synopsys_arith_10 is
  constant cS_00011 : signed(4 downto 0) := "00011";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0011_a : signed(0 to 3) := "0011";
  constant cS_0Z10 : signed(3 downto 0) := "0Z10";
  constant cS_110 : signed(2 downto 0) := "110";
  constant cS_110_a : signed(0 to 2) := "110";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_H0L1 : signed(3 downto 0) := "H0L1";
  constant cU_0011 : unsigned(3 downto 0) := "0011";
  constant cU_0011_a : unsigned(0 to 3) := "0011";
  constant cU_01111 : unsigned(4 downto 0) := "01111";
  constant cU_01X0 : unsigned(3 downto 0) := "01X0";
  constant cU_101 : unsigned(2 downto 0) := "101";
  constant cU_101_a : unsigned(0 to 2) := "101";
  constant cU_1111 : unsigned(3 downto 0) := "1111";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant lut : string(1 to 9) := "UX01ZWLH-";
  function img(x : std_logic_vector) return string is
    variable r : string(1 to x'length); variable k : integer := 1;
  begin
    for i in x'range loop r(k) := lut(std_logic'pos(x(i)) + 1); k := k + 1; end loop;
    return r;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure chk(got : std_logic_vector; want : string; name : string) is
    begin
      assert img(got) = want report name & " got " & img(got) & " want " & want severity error;
      if img(got) /= want then ok := false; end if;
    end procedure;
    procedure chkb(got : boolean; want : boolean; name : string) is
    begin
      assert got = want report name & " got " & boolean'image(got) severity error;
      if got /= want then ok := false; end if;
    end procedure;
  begin
    chkb(cU_0011_a < cS_0011, false, "< US aligned0");  -- :1397 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cU_1111 < cS_1111, false, "< US aligned1");  -- :1397 is_less of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> false
    chkb(cU_101 < cS_110, false, "< US aligned2");  -- :1397 is_less of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=1110 -> false
    chkb(cU_0011 < cS_1111, false, "< US shift0");  -- :1397 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 < cS_110_a, false, "< US shift1");  -- :1397 is_less of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11110 -> false
    chkb(cU_101_a < cS_00011, false, "< US shift2");  -- :1397 is_less of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> false
    chkb(cU_H0L1 < cS_0011, false, "< US H/L");  -- :1397 is_less of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> false
    chkb(cU_01X0 < cS_1111, false, "< US meta-left");  -- :1397 is_less of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 < cS_0Z10, false, "< US meta-right");  -- :1397 is_less of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cS_0011_a < cU_0011, false, "< SU aligned0");  -- :1407 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cS_1111 < cU_1111, true, "< SU aligned1");  -- :1407 is_less of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> true
    chkb(cS_110 < cU_101, true, "< SU aligned2");  -- :1407 is_less of CONV_SIGNED(L)=1110 CONV_SIGNED(R)=0101 -> true
    chkb(cS_0011 < cU_1111, true, "< SU shift0");  -- :1407 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> true
    chkb(cS_1111 < cU_101_a, true, "< SU shift1");  -- :1407 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(cS_110_a < cU_01111, true, "< SU shift2");  -- :1407 is_less of CONV_SIGNED(L)=111110 CONV_SIGNED(R)=001111 -> true
    chkb(cS_H0L1 < cU_0011, true, "< SU H/L");  -- :1407 is_less of CONV_SIGNED(L)=11001 CONV_SIGNED(R)=00011 -> true
    chkb(cS_0Z10 < cU_1111, false, "< SU meta-left");  -- :1407 is_less of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 < cU_01X0, true, "< SU meta-right");  -- :1407 is_less of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> true
    chkb(cU_0011_a <= cS_0011, true, "<= US aligned0");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cU_1111 <= cS_1111, false, "<= US aligned1");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> false
    chkb(cU_101 <= cS_110, false, "<= US aligned2");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=1110 -> false
    chkb(cU_0011 <= cS_1111, false, "<= US shift0");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 <= cS_110_a, false, "<= US shift1");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11110 -> false
    chkb(cU_101_a <= cS_00011, false, "<= US shift2");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> false
    chkb(cU_H0L1 <= cS_0011, false, "<= US H/L");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> false
    chkb(cU_01X0 <= cS_1111, false, "<= US meta-left");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 <= cS_0Z10, false, "<= US meta-right");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cS_0011_a <= cU_0011, true, "<= SU aligned0");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cS_1111 <= cU_1111, true, "<= SU aligned1");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> true
    chkb(cS_110 <= cU_101, true, "<= SU aligned2");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=1110 CONV_SIGNED(R)=0101 -> true
    chkb(cS_0011 <= cU_1111, true, "<= SU shift0");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> true
    chkb(cS_1111 <= cU_101_a, true, "<= SU shift1");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(cS_110_a <= cU_01111, true, "<= SU shift2");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=111110 CONV_SIGNED(R)=001111 -> true
    chkb(cS_H0L1 <= cU_0011, true, "<= SU H/L");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=11001 CONV_SIGNED(R)=00011 -> true
    chkb(cS_0Z10 <= cU_1111, false, "<= SU meta-left");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 <= cU_01X0, true, "<= SU meta-right");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> true
    chkb(cU_0011_a > cS_0011, false, "> US aligned0");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cU_1111 > cS_1111, true, "> US aligned1");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> true
    chkb(cU_101 > cS_110, true, "> US aligned2");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=1110 -> true
    chkb(cU_0011 > cS_1111, true, "> US shift0");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 > cS_110_a, true, "> US shift1");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11110 -> true
    chkb(cU_101_a > cS_00011, true, "> US shift2");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> true
    chkb(cU_H0L1 > cS_0011, true, "> US H/L");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> true
    chkb(cU_01X0 > cS_1111, true, "> US meta-left");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 > cS_0Z10, false, "> US meta-right");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cS_0011_a > cU_0011, false, "> SU aligned0");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cS_1111 > cU_1111, false, "> SU aligned1");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> false
    chkb(cS_110 > cU_101, false, "> SU aligned2");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=1110 CONV_SIGNED(R)=0101 -> false
    chkb(cS_0011 > cU_1111, false, "> SU shift0");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 > cU_101_a, false, "> SU shift1");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(cS_110_a > cU_01111, false, "> SU shift2");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=111110 CONV_SIGNED(R)=001111 -> false
    chkb(cS_H0L1 > cU_0011, false, "> SU H/L");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=11001 CONV_SIGNED(R)=00011 -> false
    chkb(cS_0Z10 > cU_1111, false, "> SU meta-left");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 > cU_01X0, false, "> SU meta-right");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cU_0011_a >= cS_0011, true, ">= US aligned0");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cU_1111 >= cS_1111, true, ">= US aligned1");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> true
    chkb(cU_101 >= cS_110, true, ">= US aligned2");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=1110 -> true
    chkb(cU_0011 >= cS_1111, true, ">= US shift0");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 >= cS_110_a, true, ">= US shift1");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11110 -> true
    chkb(cU_101_a >= cS_00011, true, ">= US shift2");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> true
    chkb(cU_H0L1 >= cS_0011, true, ">= US H/L");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> true
    chkb(cU_01X0 >= cS_1111, true, ">= US meta-left");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 >= cS_0Z10, false, ">= US meta-right");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cS_0011_a >= cU_0011, true, ">= SU aligned0");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cS_1111 >= cU_1111, false, ">= SU aligned1");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> false
    chkb(cS_110 >= cU_101, false, ">= SU aligned2");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=1110 CONV_SIGNED(R)=0101 -> false
    chkb(cS_0011 >= cU_1111, false, ">= SU shift0");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 >= cU_101_a, false, ">= SU shift1");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(cS_110_a >= cU_01111, false, ">= SU shift2");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=111110 CONV_SIGNED(R)=001111 -> false
    chkb(cS_H0L1 >= cU_0011, false, ">= SU H/L");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=11001 CONV_SIGNED(R)=00011 -> false
    chkb(cS_0Z10 >= cU_1111, false, ">= SU meta-left");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 >= cU_01X0, false, ">= SU meta-right");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cU_0011_a = cS_0011, true, "= US aligned0");  -- :1750 bitwise_eql of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cU_1111 = cS_1111, false, "= US aligned1");  -- :1750 bitwise_eql of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> false
    chkb(cU_101 = cS_110, false, "= US aligned2");  -- :1750 bitwise_eql of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=1110 -> false
    chkb(cU_0011 = cS_1111, false, "= US shift0");  -- :1750 bitwise_eql of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 = cS_110_a, false, "= US shift1");  -- :1750 bitwise_eql of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11110 -> false
    chkb(cU_101_a = cS_00011, false, "= US shift2");  -- :1750 bitwise_eql of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> false
    chkb(cU_H0L1 = cS_0011, false, "= US H/L");  -- :1750 bitwise_eql of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> false
    chkb(cU_01X0 = cS_1111, false, "= US meta-left");  -- :1750 bitwise_eql of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 = cS_0Z10, false, "= US meta-right");  -- :1750 bitwise_eql of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cS_0011_a = cU_0011, true, "= SU aligned0");  -- :1759 bitwise_eql of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cS_1111 = cU_1111, false, "= SU aligned1");  -- :1759 bitwise_eql of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> false
    chkb(cS_110 = cU_101, false, "= SU aligned2");  -- :1759 bitwise_eql of CONV_SIGNED(L)=1110 CONV_SIGNED(R)=0101 -> false
    chkb(cS_0011 = cU_1111, false, "= SU shift0");  -- :1759 bitwise_eql of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 = cU_101_a, false, "= SU shift1");  -- :1759 bitwise_eql of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(cS_110_a = cU_01111, false, "= SU shift2");  -- :1759 bitwise_eql of CONV_SIGNED(L)=111110 CONV_SIGNED(R)=001111 -> false
    chkb(cS_H0L1 = cU_0011, false, "= SU H/L");  -- :1759 bitwise_eql of CONV_SIGNED(L)=11001 CONV_SIGNED(R)=00011 -> false
    chkb(cS_0Z10 = cU_1111, false, "= SU meta-left");  -- :1759 bitwise_eql of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 = cU_01X0, false, "= SU meta-right");  -- :1759 bitwise_eql of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cU_0011_a /= cS_0011, false, "/= US aligned0");  -- :1824 bitwise_neq of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cU_1111 /= cS_1111, true, "/= US aligned1");  -- :1824 bitwise_neq of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> true
    chkb(cU_101 /= cS_110, true, "/= US aligned2");  -- :1824 bitwise_neq of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=1110 -> true
    chkb(cU_0011 /= cS_1111, true, "/= US shift0");  -- :1824 bitwise_neq of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 /= cS_110_a, true, "/= US shift1");  -- :1824 bitwise_neq of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11110 -> true
    chkb(cU_101_a /= cS_00011, true, "/= US shift2");  -- :1824 bitwise_neq of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> true
    chkb(cU_H0L1 /= cS_0011, true, "/= US H/L");  -- :1824 bitwise_neq of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> true
    chkb(cU_01X0 /= cS_1111, true, "/= US meta-left");  -- :1824 bitwise_neq of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 /= cS_0Z10, true, "/= US meta-right");  -- :1824 bitwise_neq of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=XXXXX -> true
    chkb(cS_0011_a /= cU_0011, false, "/= SU aligned0");  -- :1833 bitwise_neq of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cS_1111 /= cU_1111, true, "/= SU aligned1");  -- :1833 bitwise_neq of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> true
    chkb(cS_110 /= cU_101, true, "/= SU aligned2");  -- :1833 bitwise_neq of CONV_SIGNED(L)=1110 CONV_SIGNED(R)=0101 -> true
    chkb(cS_0011 /= cU_1111, true, "/= SU shift0");  -- :1833 bitwise_neq of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> true
    chkb(cS_1111 /= cU_101_a, true, "/= SU shift1");  -- :1833 bitwise_neq of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(cS_110_a /= cU_01111, true, "/= SU shift2");  -- :1833 bitwise_neq of CONV_SIGNED(L)=111110 CONV_SIGNED(R)=001111 -> true
    chkb(cS_H0L1 /= cU_0011, true, "/= SU H/L");  -- :1833 bitwise_neq of CONV_SIGNED(L)=11001 CONV_SIGNED(R)=00011 -> true
    chkb(cS_0Z10 /= cU_1111, true, "/= SU meta-left");  -- :1833 bitwise_neq of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=01111 -> true
    chkb(cS_1111 /= cU_01X0, true, "/= SU meta-right");  -- :1833 bitwise_neq of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> true
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
