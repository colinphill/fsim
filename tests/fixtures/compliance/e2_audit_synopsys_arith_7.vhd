-- fsim: top=e2_audit_synopsys_arith_7(t) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys STD_LOGIC_ARITH comparison operators (third_party/synopsys-ieee/std_logic_arith.vhdl, the body is the definition): 
-- "<" :1377-1455 and "<=" :1459-1537: both operands convert (CONV_UNSIGNED/CONV_SIGNED :2093-2260) to the overload length, then is_less/is_less_or_equal (:1276-1375).
-- A metavalue makes the converted operand all X, which the compare functions treat as neither 0 nor 1 (a0/b1 false).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_7 is end entity;

architecture t of e2_audit_synopsys_arith_7 is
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
    chkb(cU_0011_a < cU_0011, false, "< UU aligned0");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=0011 -> false
    chkb(cU_1111 < cU_1111, false, "< UU aligned1");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_101 < cU_101, false, "< UU aligned2");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=101 CONV_UNSIGNED(R)=101 -> false
    chkb(cU_0011 < cU_1111, true, "< UU shift0");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=1111 -> true
    chkb(cU_1111 < cU_101_a, false, "< UU shift1");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=0101 -> false
    chkb(cU_101_a < cU_01111, true, "< UU shift2");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=00101 CONV_UNSIGNED(R)=01111 -> true
    chkb(cU_H0L1 < cU_0011, false, "< UU H/L");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=1001 CONV_UNSIGNED(R)=0011 -> false
    chkb(cU_01X0 < cU_1111, false, "< UU meta-left");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=XXXX CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_1111 < cU_01X0, false, "< UU meta-right");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=XXXX -> false
    chkb(cS_0011_a < cS_0011, false, "< SS aligned0");  -- :1387 is_less of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> false
    chkb(cS_1111 < cS_1111, false, "< SS aligned1");  -- :1387 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> false
    chkb(cS_110 < cS_110, false, "< SS aligned2");  -- :1387 is_less of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> false
    chkb(cS_0011 < cS_1111, false, "< SS shift0");  -- :1387 is_less of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> false
    chkb(cS_1111 < cS_110_a, false, "< SS shift1");  -- :1387 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1110 -> false
    chkb(cS_110_a < cS_00011, true, "< SS shift2");  -- :1387 is_less of CONV_SIGNED(L)=11110 CONV_SIGNED(R)=00011 -> true
    chkb(cS_H0L1 < cS_0011, true, "< SS H/L");  -- :1387 is_less of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> true
    chkb(cS_0Z10 < cS_1111, false, "< SS meta-left");  -- :1387 is_less of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> false
    chkb(cS_1111 < cS_0Z10, true, "< SS meta-right");  -- :1387 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> true
    chkb(cU_0011_a < 3, false, "< UI aligned0");  -- :1417 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cU_1111 < (-1), false, "< UI aligned1");  -- :1417 is_less of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> false
    chkb(cU_101 < 5, false, "< UI aligned2");  -- :1417 is_less of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> false
    chkb(cU_0011 < (-1), false, "< UI shift0");  -- :1417 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 < 5, false, "< UI shift1");  -- :1417 is_less of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=00101 -> false
    chkb(cU_101_a < 6, true, "< UI shift2");  -- :1417 is_less of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0110 -> true
    chkb(cU_H0L1 < 3, false, "< UI H/L");  -- :1417 is_less of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> false
    chkb(cU_01X0 < (-1), false, "< UI meta-left");  -- :1417 is_less of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> false
    chkb(3 < cU_0011, false, "< IU aligned0");  -- :1427 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb((-1) < cU_1111, true, "< IU aligned1");  -- :1427 is_less of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> true
    chkb(5 < cU_101, false, "< IU aligned2");  -- :1427 is_less of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> false
    chkb(3 < cU_1111, true, "< IU shift0");  -- :1427 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> true
    chkb((-1) < cU_101_a, true, "< IU shift1");  -- :1427 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(5 < cU_01111, true, "< IU shift2");  -- :1427 is_less of CONV_SIGNED(L)=000101 CONV_SIGNED(R)=001111 -> true
    chkb(100 < cU_0011, false, "< IU H/L");  -- :1427 is_less of CONV_SIGNED(L)=00100 CONV_SIGNED(R)=00011 -> false
    chkb((-1) < cU_01X0, true, "< IU meta-right");  -- :1427 is_less of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> true
    chkb(cS_0011_a < 3, false, "< SI aligned0");  -- :1437 is_less of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> false
    chkb(cS_1111 < (-1), false, "< SI aligned1");  -- :1437 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> false
    chkb(cS_110 < 5, false, "< SI aligned2");  -- :1437 is_less of CONV_SIGNED(L)=110 CONV_SIGNED(R)=101 -> false
    chkb(cS_0011 < (-1), false, "< SI shift0");  -- :1437 is_less of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> false
    chkb(cS_1111 < 5, true, "< SI shift1");  -- :1437 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(cS_110_a < 6, false, "< SI shift2");  -- :1437 is_less of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> false
    chkb(cS_H0L1 < 3, true, "< SI H/L");  -- :1437 is_less of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> true
    chkb(cS_0Z10 < (-1), false, "< SI meta-left");  -- :1437 is_less of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> false
    chkb(3 < cS_0011, false, "< IS aligned0");  -- :1447 is_less of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> false
    chkb((-1) < cS_1111, false, "< IS aligned1");  -- :1447 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> false
    chkb(5 < cS_110, true, "< IS aligned2");  -- :1447 is_less of CONV_SIGNED(L)=101 CONV_SIGNED(R)=110 -> true
    chkb(3 < cS_1111, false, "< IS shift0");  -- :1447 is_less of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> false
    chkb((-1) < cS_110_a, false, "< IS shift1");  -- :1447 is_less of CONV_SIGNED(L)=111 CONV_SIGNED(R)=110 -> false
    chkb(5 < cS_00011, false, "< IS shift2");  -- :1447 is_less of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> false
    chkb(100 < cS_0011, false, "< IS H/L");  -- :1447 is_less of CONV_SIGNED(L)=0100 CONV_SIGNED(R)=0011 -> false
    chkb((-1) < cS_0Z10, true, "< IS meta-right");  -- :1447 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> true
    chkb(cU_0011_a <= cU_0011, true, "<= UU aligned0");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=0011 -> true
    chkb(cU_1111 <= cU_1111, true, "<= UU aligned1");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=1111 -> true
    chkb(cU_101 <= cU_101, true, "<= UU aligned2");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=101 CONV_UNSIGNED(R)=101 -> true
    chkb(cU_0011 <= cU_1111, true, "<= UU shift0");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=1111 -> true
    chkb(cU_1111 <= cU_101_a, false, "<= UU shift1");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=0101 -> false
    chkb(cU_101_a <= cU_01111, true, "<= UU shift2");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=00101 CONV_UNSIGNED(R)=01111 -> true
    chkb(cU_H0L1 <= cU_0011, false, "<= UU H/L");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=1001 CONV_UNSIGNED(R)=0011 -> false
    chkb(cU_01X0 <= cU_1111, true, "<= UU meta-left");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=XXXX CONV_UNSIGNED(R)=1111 -> true
    chkb(cU_1111 <= cU_01X0, false, "<= UU meta-right");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=XXXX -> false
    chkb(cS_0011_a <= cS_0011, true, "<= SS aligned0");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> true
    chkb(cS_1111 <= cS_1111, true, "<= SS aligned1");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> true
    chkb(cS_110 <= cS_110, true, "<= SS aligned2");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> true
    chkb(cS_0011 <= cS_1111, false, "<= SS shift0");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> false
    chkb(cS_1111 <= cS_110_a, false, "<= SS shift1");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1110 -> false
    chkb(cS_110_a <= cS_00011, true, "<= SS shift2");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=11110 CONV_SIGNED(R)=00011 -> true
    chkb(cS_H0L1 <= cS_0011, true, "<= SS H/L");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> true
    chkb(cS_0Z10 <= cS_1111, false, "<= SS meta-left");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> false
    chkb(cS_1111 <= cS_0Z10, true, "<= SS meta-right");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> true
    chkb(cU_0011_a <= 3, true, "<= UI aligned0");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cU_1111 <= (-1), false, "<= UI aligned1");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> false
    chkb(cU_101 <= 5, true, "<= UI aligned2");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> true
    chkb(cU_0011 <= (-1), false, "<= UI shift0");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 <= 5, false, "<= UI shift1");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=00101 -> false
    chkb(cU_101_a <= 6, true, "<= UI shift2");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0110 -> true
    chkb(cU_H0L1 <= 3, false, "<= UI H/L");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> false
    chkb(cU_01X0 <= (-1), false, "<= UI meta-left");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> false
    chkb(3 <= cU_0011, true, "<= IU aligned0");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb((-1) <= cU_1111, true, "<= IU aligned1");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> true
    chkb(5 <= cU_101, true, "<= IU aligned2");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> true
    chkb(3 <= cU_1111, true, "<= IU shift0");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> true
    chkb((-1) <= cU_101_a, true, "<= IU shift1");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(5 <= cU_01111, true, "<= IU shift2");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=000101 CONV_SIGNED(R)=001111 -> true
    chkb(100 <= cU_0011, false, "<= IU H/L");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=00100 CONV_SIGNED(R)=00011 -> false
    chkb((-1) <= cU_01X0, true, "<= IU meta-right");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> true
    chkb(cS_0011_a <= 3, true, "<= SI aligned0");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> true
    chkb(cS_1111 <= (-1), true, "<= SI aligned1");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> true
    chkb(cS_110 <= 5, false, "<= SI aligned2");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=110 CONV_SIGNED(R)=101 -> false
    chkb(cS_0011 <= (-1), false, "<= SI shift0");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> false
    chkb(cS_1111 <= 5, true, "<= SI shift1");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(cS_110_a <= 6, true, "<= SI shift2");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> true
    chkb(cS_H0L1 <= 3, true, "<= SI H/L");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> true
    chkb(cS_0Z10 <= (-1), false, "<= SI meta-left");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> false
    chkb(3 <= cS_0011, true, "<= IS aligned0");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> true
    chkb((-1) <= cS_1111, true, "<= IS aligned1");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> true
    chkb(5 <= cS_110, true, "<= IS aligned2");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=101 CONV_SIGNED(R)=110 -> true
    chkb(3 <= cS_1111, false, "<= IS shift0");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> false
    chkb((-1) <= cS_110_a, false, "<= IS shift1");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=111 CONV_SIGNED(R)=110 -> false
    chkb(5 <= cS_00011, false, "<= IS shift2");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> false
    chkb(100 <= cS_0011, false, "<= IS H/L");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=0100 CONV_SIGNED(R)=0011 -> false
    chkb((-1) <= cS_0Z10, true, "<= IS meta-right");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> true
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
