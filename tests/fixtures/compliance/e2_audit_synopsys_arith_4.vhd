-- fsim: top=e2_audit_synopsys_arith_4(t) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys STD_LOGIC_ARITH "*" on UNSIGNED*UNSIGNED and SIGNED*SIGNED (third_party/synopsys-ieee/std_logic_arith.vhdl :601-669, mult :414-486):
-- result length is L'length+R'length (mult(A,B) returns (A'length+B'length-1 downto 0), :428,:458); a metavalue operand gives all X (CONV_* :2118-2243, mult :437,:467); signed mult sign-magnitude :441-455.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_4 is end entity;

architecture t of e2_audit_synopsys_arith_4 is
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
    variable r_s6 : signed(5 downto 0);
    variable r_s7 : signed(6 downto 0);
    variable r_s8 : signed(7 downto 0);
    variable r_u6 : unsigned(5 downto 0);
    variable r_u7 : unsigned(6 downto 0);
    variable r_u8 : unsigned(7 downto 0);
    variable r_v6 : std_logic_vector(5 downto 0);
    variable r_v7 : std_logic_vector(6 downto 0);
    variable r_v8 : std_logic_vector(7 downto 0);
  begin
    r_u8 := cU_0011_a * cU_0011; chk(std_logic_vector(r_u8), "00001001", "* UU aligned0");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 00001001
    r_u8 := cU_1111 * cU_1111; chk(std_logic_vector(r_u8), "11100001", "* UU aligned1");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 11100001
    r_u6 := cU_101 * cU_101; chk(std_logic_vector(r_u6), "011001", "* UU aligned2");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 011001
    r_u8 := cU_0011 * cU_1111; chk(std_logic_vector(r_u8), "00101101", "* UU shift0");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 00101101
    r_u7 := cU_1111 * cU_101_a; chk(std_logic_vector(r_u7), "1001011", "* UU shift1");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 1001011
    r_u8 := cU_101_a * cU_01111; chk(std_logic_vector(r_u8), "01001011", "* UU shift2");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 01001011
    r_u8 := cU_H0L1 * cU_0011; chk(std_logic_vector(r_u8), "00011011", "* UU H/L");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 00011011
    r_u8 := cU_01X0 * cU_1111; chk(std_logic_vector(r_u8), "XXXXXXXX", "* UU meta-left");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_u8 := cU_1111 * cU_01X0; chk(std_logic_vector(r_u8), "XXXXXXXX", "* UU meta-right");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_u8 := cU_0000 * cU_1111; chk(std_logic_vector(r_u8), "00000000", "* UU edge-a");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_u8 := cU_1111 * cU_0110; chk(std_logic_vector(r_u8), "01011010", "* UU edge-b");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 01011010
    r_u8 := cU_0110 * cU_0000; chk(std_logic_vector(r_u8), "00000000", "* UU edge-c");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_v8 := cU_0011_a * cU_0011; chk(r_v8, "00001001", "* UU>V aligned0");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 00001001
    r_v8 := cU_1111 * cU_1111; chk(r_v8, "11100001", "* UU>V aligned1");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 11100001
    r_v6 := cU_101 * cU_101; chk(r_v6, "011001", "* UU>V aligned2");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 011001
    r_v8 := cU_0011 * cU_1111; chk(r_v8, "00101101", "* UU>V shift0");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 00101101
    r_v7 := cU_1111 * cU_101_a; chk(r_v7, "1001011", "* UU>V shift1");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 1001011
    r_v8 := cU_101_a * cU_01111; chk(r_v8, "01001011", "* UU>V shift2");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 01001011
    r_v8 := cU_H0L1 * cU_0011; chk(r_v8, "00011011", "* UU>V H/L");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 00011011
    r_v8 := cU_01X0 * cU_1111; chk(r_v8, "XXXXXXXX", "* UU>V meta-left");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_v8 := cU_1111 * cU_01X0; chk(r_v8, "XXXXXXXX", "* UU>V meta-right");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_v8 := cU_0000 * cU_1111; chk(r_v8, "00000000", "* UU>V edge-a");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_v8 := cU_1111 * cU_0110; chk(r_v8, "01011010", "* UU>V edge-b");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 01011010
    r_v8 := cU_0110 * cU_0000; chk(r_v8, "00000000", "* UU>V edge-c");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_s8 := cS_0011_a * cS_0011; chk(std_logic_vector(r_s8), "00001001", "* SS aligned0");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 00001001
    r_s8 := cS_1111 * cS_1111; chk(std_logic_vector(r_s8), "00000001", "* SS aligned1");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 00000001
    r_s6 := cS_110 * cS_110; chk(std_logic_vector(r_s6), "000100", "* SS aligned2");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 000100
    r_s8 := cS_0011 * cS_1111; chk(std_logic_vector(r_s8), "11111101", "* SS shift0");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 11111101
    r_s7 := cS_1111 * cS_110_a; chk(std_logic_vector(r_s7), "0000010", "* SS shift1");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 0000010
    r_s8 := cS_110_a * cS_00011; chk(std_logic_vector(r_s8), "11111010", "* SS shift2");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 11111010
    r_s8 := cS_H0L1 * cS_0011; chk(std_logic_vector(r_s8), "11101011", "* SS H/L");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 11101011
    r_s8 := cS_0Z10 * cS_1111; chk(std_logic_vector(r_s8), "XXXXXXXX", "* SS meta-left");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_s8 := cS_1111 * cS_0Z10; chk(std_logic_vector(r_s8), "XXXXXXXX", "* SS meta-right");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_s8 := cS_1000 * cS_0000; chk(std_logic_vector(r_s8), "00000000", "* SS edge-a");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_s8 := cS_0000 * cS_1111; chk(std_logic_vector(r_s8), "00000000", "* SS edge-b");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_s8 := cS_1111 * cS_1000; chk(std_logic_vector(r_s8), "00001000", "* SS edge-c");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 00001000
    r_v8 := cS_0011_a * cS_0011; chk(r_v8, "00001001", "* SS>V aligned0");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 00001001
    r_v8 := cS_1111 * cS_1111; chk(r_v8, "00000001", "* SS>V aligned1");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 00000001
    r_v6 := cS_110 * cS_110; chk(r_v6, "000100", "* SS>V aligned2");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 000100
    r_v8 := cS_0011 * cS_1111; chk(r_v8, "11111101", "* SS>V shift0");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 11111101
    r_v7 := cS_1111 * cS_110_a; chk(r_v7, "0000010", "* SS>V shift1");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 0000010
    r_v8 := cS_110_a * cS_00011; chk(r_v8, "11111010", "* SS>V shift2");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 11111010
    r_v8 := cS_H0L1 * cS_0011; chk(r_v8, "11101011", "* SS>V H/L");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 11101011
    r_v8 := cS_0Z10 * cS_1111; chk(r_v8, "XXXXXXXX", "* SS>V meta-left");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_v8 := cS_1111 * cS_0Z10; chk(r_v8, "XXXXXXXX", "* SS>V meta-right");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_v8 := cS_1000 * cS_0000; chk(r_v8, "00000000", "* SS>V edge-a");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_v8 := cS_0000 * cS_1111; chk(r_v8, "00000000", "* SS>V edge-b");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_v8 := cS_1111 * cS_1000; chk(r_v8, "00001000", "* SS>V edge-c");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 00001000
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
