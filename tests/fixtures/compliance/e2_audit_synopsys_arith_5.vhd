-- fsim: top=e2_audit_synopsys_arith_5(t) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys STD_LOGIC_ARITH "*" with one UNSIGNED and one SIGNED operand (:617-632,:652-669): the UNSIGNED operand converts with CONV_SIGNED to length+1 (zero extension), result length L'length+R'length+1.
-- CHANGED RESULT expected: the projected package rejects these operators (FSIM-ELAB-067).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_5 is end entity;

architecture t of e2_audit_synopsys_arith_5 is
  constant cS_0000 : signed(3 downto 0) := "0000";
  constant cS_00011 : signed(4 downto 0) := "00011";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0011_a : signed(0 to 3) := "0011";
  constant cS_0Z10 : signed(3 downto 0) := "0Z10";
  constant cS_1000 : signed(3 downto 0) := "1000";
  constant cS_110 : signed(2 downto 0) := "110";
  constant cS_110_a : signed(0 to 2) := "110";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_H0L1 : signed(3 downto 0) := "H0L1";
  constant cU_0000 : unsigned(3 downto 0) := "0000";
  constant cU_0011 : unsigned(3 downto 0) := "0011";
  constant cU_0011_a : unsigned(0 to 3) := "0011";
  constant cU_0110 : unsigned(3 downto 0) := "0110";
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
    variable r_s7 : signed(6 downto 0);
    variable r_s8 : signed(7 downto 0);
    variable r_s9 : signed(8 downto 0);
    variable r_v7 : std_logic_vector(6 downto 0);
    variable r_v8 : std_logic_vector(7 downto 0);
    variable r_v9 : std_logic_vector(8 downto 0);
  begin
    r_s9 := cU_0011_a * cS_0011; chk(std_logic_vector(r_s9), "000001001", "* US aligned0");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 000001001
    r_s9 := cU_1111 * cS_1111; chk(std_logic_vector(r_s9), "111110001", "* US aligned1");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 111110001
    r_s7 := cU_101 * cS_110; chk(std_logic_vector(r_s7), "1110110", "* US aligned2");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 1110110
    r_s9 := cU_0011 * cS_1111; chk(std_logic_vector(r_s9), "111111101", "* US shift0");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 111111101
    r_s8 := cU_1111 * cS_110_a; chk(std_logic_vector(r_s8), "11100010", "* US shift1");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 11100010
    r_s9 := cU_101_a * cS_00011; chk(std_logic_vector(r_s9), "000001111", "* US shift2");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 000001111
    r_s9 := cU_H0L1 * cS_0011; chk(std_logic_vector(r_s9), "000011011", "* US H/L");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 000011011
    r_s9 := cU_01X0 * cS_1111; chk(std_logic_vector(r_s9), "XXXXXXXXX", "* US meta-left");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_s9 := cU_1111 * cS_0Z10; chk(std_logic_vector(r_s9), "XXXXXXXXX", "* US meta-right");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_s9 := cU_0000 * cS_0000; chk(std_logic_vector(r_s9), "000000000", "* US edge-a");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 000000000
    r_s9 := cU_1111 * cS_1111; chk(std_logic_vector(r_s9), "111110001", "* US edge-b");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 111110001
    r_s9 := cU_0110 * cS_1000; chk(std_logic_vector(r_s9), "111010000", "* US edge-c");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 111010000
    r_v9 := cU_0011_a * cS_0011; chk(r_v9, "000001001", "* US>V aligned0");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 000001001
    r_v9 := cU_1111 * cS_1111; chk(r_v9, "111110001", "* US>V aligned1");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 111110001
    r_v7 := cU_101 * cS_110; chk(r_v7, "1110110", "* US>V aligned2");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 1110110
    r_v9 := cU_0011 * cS_1111; chk(r_v9, "111111101", "* US>V shift0");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 111111101
    r_v8 := cU_1111 * cS_110_a; chk(r_v8, "11100010", "* US>V shift1");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 11100010
    r_v9 := cU_101_a * cS_00011; chk(r_v9, "000001111", "* US>V shift2");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 000001111
    r_v9 := cU_H0L1 * cS_0011; chk(r_v9, "000011011", "* US>V H/L");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 000011011
    r_v9 := cU_01X0 * cS_1111; chk(r_v9, "XXXXXXXXX", "* US>V meta-left");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_v9 := cU_1111 * cS_0Z10; chk(r_v9, "XXXXXXXXX", "* US>V meta-right");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_v9 := cU_0000 * cS_0000; chk(r_v9, "000000000", "* US>V edge-a");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 000000000
    r_v9 := cU_1111 * cS_1111; chk(r_v9, "111110001", "* US>V edge-b");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 111110001
    r_v9 := cU_0110 * cS_1000; chk(r_v9, "111010000", "* US>V edge-c");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 111010000
    r_s9 := cS_0011_a * cU_0011; chk(std_logic_vector(r_s9), "000001001", "* SU aligned0");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 000001001
    r_s9 := cS_1111 * cU_1111; chk(std_logic_vector(r_s9), "111110001", "* SU aligned1");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 111110001
    r_s7 := cS_110 * cU_101; chk(std_logic_vector(r_s7), "1110110", "* SU aligned2");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 1110110
    r_s9 := cS_0011 * cU_1111; chk(std_logic_vector(r_s9), "000101101", "* SU shift0");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 000101101
    r_s8 := cS_1111 * cU_101_a; chk(std_logic_vector(r_s8), "11111011", "* SU shift1");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 11111011
    r_s9 := cS_110_a * cU_01111; chk(std_logic_vector(r_s9), "111100010", "* SU shift2");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 111100010
    r_s9 := cS_H0L1 * cU_0011; chk(std_logic_vector(r_s9), "111101011", "* SU H/L");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 111101011
    r_s9 := cS_0Z10 * cU_1111; chk(std_logic_vector(r_s9), "XXXXXXXXX", "* SU meta-left");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_s9 := cS_1111 * cU_01X0; chk(std_logic_vector(r_s9), "XXXXXXXXX", "* SU meta-right");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_s9 := cS_1000 * cU_1111; chk(std_logic_vector(r_s9), "110001000", "* SU edge-a");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 110001000
    r_s9 := cS_0000 * cU_0110; chk(std_logic_vector(r_s9), "000000000", "* SU edge-b");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 000000000
    r_s9 := cS_1111 * cU_0000; chk(std_logic_vector(r_s9), "000000000", "* SU edge-c");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 000000000
    r_v9 := cS_0011_a * cU_0011; chk(r_v9, "000001001", "* SU>V aligned0");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 000001001
    r_v9 := cS_1111 * cU_1111; chk(r_v9, "111110001", "* SU>V aligned1");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 111110001
    r_v7 := cS_110 * cU_101; chk(r_v7, "1110110", "* SU>V aligned2");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 1110110
    r_v9 := cS_0011 * cU_1111; chk(r_v9, "000101101", "* SU>V shift0");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 000101101
    r_v8 := cS_1111 * cU_101_a; chk(r_v8, "11111011", "* SU>V shift1");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 11111011
    r_v9 := cS_110_a * cU_01111; chk(r_v9, "111100010", "* SU>V shift2");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 111100010
    r_v9 := cS_H0L1 * cU_0011; chk(r_v9, "111101011", "* SU>V H/L");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 111101011
    r_v9 := cS_0Z10 * cU_1111; chk(r_v9, "XXXXXXXXX", "* SU>V meta-left");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_v9 := cS_1111 * cU_01X0; chk(r_v9, "XXXXXXXXX", "* SU>V meta-right");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_v9 := cS_1000 * cU_1111; chk(r_v9, "110001000", "* SU>V edge-a");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 110001000
    r_v9 := cS_0000 * cU_0110; chk(r_v9, "000000000", "* SU>V edge-b");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 000000000
    r_v9 := cS_1111 * cU_0000; chk(r_v9, "000000000", "* SU>V edge-c");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 000000000
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
