-- fsim: top=e2_audit_synopsys_arith_8(t) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys STD_LOGIC_ARITH comparison operators (third_party/synopsys-ieee/std_logic_arith.vhdl, the body is the definition): 
-- ">" :1541-1619 and ">=" :1623-1700: is_less / is_less_or_equal with the operands swapped (:1276-1375).
-- A metavalue makes the converted operand all X, which the compare functions treat as neither 0 nor 1 (a0/b1 false).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_8 is end entity;

architecture t of e2_audit_synopsys_arith_8 is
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
    chkb(cU_0011_a > cU_0011, false, "> UU aligned0");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=0011 -> false
    chkb(cU_1111 > cU_1111, false, "> UU aligned1");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_101 > cU_101, false, "> UU aligned2");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=101 CONV_UNSIGNED(R)=101 -> false
    chkb(cU_0011 > cU_1111, false, "> UU shift0");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_1111 > cU_101_a, true, "> UU shift1");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=0101 -> true
    chkb(cU_101_a > cU_01111, false, "> UU shift2");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=00101 CONV_UNSIGNED(R)=01111 -> false
    chkb(cU_H0L1 > cU_0011, true, "> UU H/L");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=1001 CONV_UNSIGNED(R)=0011 -> true
    chkb(cU_01X0 > cU_1111, false, "> UU meta-left");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=XXXX CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_1111 > cU_01X0, false, "> UU meta-right");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=XXXX -> false
    chkb(cS_0011_a > cS_0011, false, "> SS aligned0");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> false
    chkb(cS_1111 > cS_1111, false, "> SS aligned1");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> false
    chkb(cS_110 > cS_110, false, "> SS aligned2");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> false
    chkb(cS_0011 > cS_1111, true, "> SS shift0");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> true
    chkb(cS_1111 > cS_110_a, true, "> SS shift1");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1110 -> true
    chkb(cS_110_a > cS_00011, false, "> SS shift2");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=11110 CONV_SIGNED(R)=00011 -> false
    chkb(cS_H0L1 > cS_0011, false, "> SS H/L");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> false
    chkb(cS_0Z10 > cS_1111, true, "> SS meta-left");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> true
    chkb(cS_1111 > cS_0Z10, false, "> SS meta-right");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> false
    chkb(cU_0011_a > 3, false, "> UI aligned0");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cU_1111 > (-1), true, "> UI aligned1");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> true
    chkb(cU_101 > 5, false, "> UI aligned2");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> false
    chkb(cU_0011 > (-1), true, "> UI shift0");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 > 5, true, "> UI shift1");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=00101 -> true
    chkb(cU_101_a > 6, false, "> UI shift2");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0110 -> false
    chkb(cU_H0L1 > 3, true, "> UI H/L");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> true
    chkb(cU_01X0 > (-1), true, "> UI meta-left");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> true
    chkb(3 > cU_0011, false, "> IU aligned0");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb((-1) > cU_1111, false, "> IU aligned1");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> false
    chkb(5 > cU_101, false, "> IU aligned2");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> false
    chkb(3 > cU_1111, false, "> IU shift0");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> false
    chkb((-1) > cU_101_a, false, "> IU shift1");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(5 > cU_01111, false, "> IU shift2");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=000101 CONV_SIGNED(R)=001111 -> false
    chkb(100 > cU_0011, true, "> IU H/L");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=00100 CONV_SIGNED(R)=00011 -> true
    chkb((-1) > cU_01X0, false, "> IU meta-right");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cS_0011_a > 3, false, "> SI aligned0");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> false
    chkb(cS_1111 > (-1), false, "> SI aligned1");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> false
    chkb(cS_110 > 5, true, "> SI aligned2");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=110 CONV_SIGNED(R)=101 -> true
    chkb(cS_0011 > (-1), true, "> SI shift0");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> true
    chkb(cS_1111 > 5, false, "> SI shift1");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(cS_110_a > 6, false, "> SI shift2");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> false
    chkb(cS_H0L1 > 3, false, "> SI H/L");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> false
    chkb(cS_0Z10 > (-1), true, "> SI meta-left");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> true
    chkb(3 > cS_0011, false, "> IS aligned0");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> false
    chkb((-1) > cS_1111, false, "> IS aligned1");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> false
    chkb(5 > cS_110, false, "> IS aligned2");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=101 CONV_SIGNED(R)=110 -> false
    chkb(3 > cS_1111, true, "> IS shift0");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> true
    chkb((-1) > cS_110_a, true, "> IS shift1");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=111 CONV_SIGNED(R)=110 -> true
    chkb(5 > cS_00011, true, "> IS shift2");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> true
    chkb(100 > cS_0011, true, "> IS H/L");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=0100 CONV_SIGNED(R)=0011 -> true
    chkb((-1) > cS_0Z10, false, "> IS meta-right");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> false
    chkb(cU_0011_a >= cU_0011, true, ">= UU aligned0");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=0011 -> true
    chkb(cU_1111 >= cU_1111, true, ">= UU aligned1");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=1111 -> true
    chkb(cU_101 >= cU_101, true, ">= UU aligned2");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=101 CONV_UNSIGNED(R)=101 -> true
    chkb(cU_0011 >= cU_1111, false, ">= UU shift0");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_1111 >= cU_101_a, true, ">= UU shift1");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=0101 -> true
    chkb(cU_101_a >= cU_01111, false, ">= UU shift2");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=00101 CONV_UNSIGNED(R)=01111 -> false
    chkb(cU_H0L1 >= cU_0011, true, ">= UU H/L");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=1001 CONV_UNSIGNED(R)=0011 -> true
    chkb(cU_01X0 >= cU_1111, false, ">= UU meta-left");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=XXXX CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_1111 >= cU_01X0, true, ">= UU meta-right");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=XXXX -> true
    chkb(cS_0011_a >= cS_0011, true, ">= SS aligned0");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> true
    chkb(cS_1111 >= cS_1111, true, ">= SS aligned1");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> true
    chkb(cS_110 >= cS_110, true, ">= SS aligned2");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> true
    chkb(cS_0011 >= cS_1111, true, ">= SS shift0");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> true
    chkb(cS_1111 >= cS_110_a, true, ">= SS shift1");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1110 -> true
    chkb(cS_110_a >= cS_00011, false, ">= SS shift2");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=11110 CONV_SIGNED(R)=00011 -> false
    chkb(cS_H0L1 >= cS_0011, false, ">= SS H/L");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> false
    chkb(cS_0Z10 >= cS_1111, true, ">= SS meta-left");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> true
    chkb(cS_1111 >= cS_0Z10, false, ">= SS meta-right");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> false
    chkb(cU_0011_a >= 3, true, ">= UI aligned0");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cU_1111 >= (-1), true, ">= UI aligned1");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> true
    chkb(cU_101 >= 5, true, ">= UI aligned2");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> true
    chkb(cU_0011 >= (-1), true, ">= UI shift0");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 >= 5, true, ">= UI shift1");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=00101 -> true
    chkb(cU_101_a >= 6, false, ">= UI shift2");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0110 -> false
    chkb(cU_H0L1 >= 3, true, ">= UI H/L");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> true
    chkb(cU_01X0 >= (-1), true, ">= UI meta-left");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> true
    chkb(3 >= cU_0011, true, ">= IU aligned0");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb((-1) >= cU_1111, false, ">= IU aligned1");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> false
    chkb(5 >= cU_101, true, ">= IU aligned2");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> true
    chkb(3 >= cU_1111, false, ">= IU shift0");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> false
    chkb((-1) >= cU_101_a, false, ">= IU shift1");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(5 >= cU_01111, false, ">= IU shift2");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=000101 CONV_SIGNED(R)=001111 -> false
    chkb(100 >= cU_0011, true, ">= IU H/L");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=00100 CONV_SIGNED(R)=00011 -> true
    chkb((-1) >= cU_01X0, false, ">= IU meta-right");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cS_0011_a >= 3, true, ">= SI aligned0");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> true
    chkb(cS_1111 >= (-1), true, ">= SI aligned1");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> true
    chkb(cS_110 >= 5, true, ">= SI aligned2");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=110 CONV_SIGNED(R)=101 -> true
    chkb(cS_0011 >= (-1), true, ">= SI shift0");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> true
    chkb(cS_1111 >= 5, false, ">= SI shift1");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(cS_110_a >= 6, true, ">= SI shift2");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> true
    chkb(cS_H0L1 >= 3, false, ">= SI H/L");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> false
    chkb(cS_0Z10 >= (-1), true, ">= SI meta-left");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> true
    chkb(3 >= cS_0011, true, ">= IS aligned0");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> true
    chkb((-1) >= cS_1111, true, ">= IS aligned1");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> true
    chkb(5 >= cS_110, false, ">= IS aligned2");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=101 CONV_SIGNED(R)=110 -> false
    chkb(3 >= cS_1111, true, ">= IS shift0");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> true
    chkb((-1) >= cS_110_a, true, ">= IS shift1");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=111 CONV_SIGNED(R)=110 -> true
    chkb(5 >= cS_00011, true, ">= IS shift2");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> true
    chkb(100 >= cS_0011, true, ">= IS H/L");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=0100 CONV_SIGNED(R)=0011 -> true
    chkb((-1) >= cS_0Z10, false, ">= IS meta-right");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> false
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
