-- fsim: top=e2_audit_synopsys_misc_5(test) std=1993
-- SPDX-License-Identifier: Apache-2.0
--
-- BD2 E2 D-a2 audit: Synopsys STD_LOGIC_UNSIGNED operators whose second operand
-- is a STD_LOGIC scalar (std_logic_unsigned.vhdl U:125-139 "+", U:162-179 "-"),
-- over std_logic_arith.vhdl A:754-770 (+ UNSIGNED,STD_ULOGIC) and A:1009-1028
-- (- UNSIGNED,STD_ULOGIC).  Citations A: = std_logic_arith.vhdl, U: = std_logic_unsigned.vhdl.
-- Metavalue rule: MAKE_BINARY (A:230-238) maps X/U/Z/W/- to X, L->0, H->1.
-- The scalar operands are std_logic variables (s1 = '1', sx = 'X', sh = 'H');
-- the character-literal form is e2_audit_synopsys_misc_7.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;
use ieee.std_logic_unsigned.all;
entity e2_audit_synopsys_misc_5 is
end entity;

architecture test of e2_audit_synopsys_misc_5 is
  shared variable ok : boolean := true;
  function v(s : string) return std_logic_vector is
    variable r : std_logic_vector(s'length - 1 downto 0);
    variable k : integer := s'length - 1;
  begin
    for i in 0 to s'length - 1 loop
      case s(s'low + i) is
        when 'U' => r(k) := 'U'; when 'X' => r(k) := 'X';
        when '0' => r(k) := '0'; when '1' => r(k) := '1';
        when 'Z' => r(k) := 'Z'; when 'W' => r(k) := 'W';
        when 'L' => r(k) := 'L'; when 'H' => r(k) := 'H';
        when others => r(k) := '-';
      end case;
      k := k - 1;
    end loop;
    return r;
  end function;
  procedure cv1(got : std_logic_vector(0 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 1);
  begin
    for i in 0 to 0 loop
      r(i + 1) := t(std_ulogic'pos(got(0 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv2(got : std_logic_vector(1 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 2);
  begin
    for i in 0 to 1 loop
      r(i + 1) := t(std_ulogic'pos(got(1 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv3(got : std_logic_vector(2 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 3);
  begin
    for i in 0 to 2 loop
      r(i + 1) := t(std_ulogic'pos(got(2 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv4(got : std_logic_vector(3 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 4);
  begin
    for i in 0 to 3 loop
      r(i + 1) := t(std_ulogic'pos(got(3 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv7(got : std_logic_vector(6 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 7);
  begin
    for i in 0 to 6 loop
      r(i + 1) := t(std_ulogic'pos(got(6 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv8(got : std_logic_vector(7 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 8);
  begin
    for i in 0 to 7 loop
      r(i + 1) := t(std_ulogic'pos(got(7 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv9(got : std_logic_vector(8 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 9);
  begin
    for i in 0 to 8 loop
      r(i + 1) := t(std_ulogic'pos(got(8 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv16(got : std_logic_vector(15 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 16);
  begin
    for i in 0 to 15 loop
      r(i + 1) := t(std_ulogic'pos(got(15 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv32(got : std_logic_vector(31 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 32);
  begin
    for i in 0 to 31 loop
      r(i + 1) := t(std_ulogic'pos(got(31 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cb(got : boolean; exp : boolean; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_5: " & nm & " got " & boolean'image(got) & " expected " & boolean'image(exp) severity error;
    end if;
  end procedure;
  procedure ci(got : integer; exp : integer; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_5: " & nm & " got " & integer'image(got) & " expected " & integer'image(exp) severity error;
    end if;
  end procedure;
begin
  process
    variable s1 : std_logic := '1';
    variable sx : std_logic := 'X';
    variable sh : std_logic := 'H';
    variable r8 : std_logic_vector(7 downto 0);
    variable a8 : std_logic_vector(7 downto 0);
  begin
    a8 := v("11111111"); r8 := a8 + s1; cv8(r8, "00000000", "add vec+s1 255+1 (U:125-131 -> A:754-761 unsigned_plus(CONV_UNSIGNED(L,len), CONV_UNSIGNED(sul,len)); CONV_UNSIGNED(sul) A:2231-2242 puts the bit in bit 0)");
    a8 := v("00000010"); r8 := s1 + a8; cv8(r8, "00000011", "add s1+vec (U:133-139; A:763-770)");
    a8 := v("00000001"); r8 := a8 + sx; cv8(r8, "XXXXXXXX", "add vec+sx -> CONV_UNSIGNED(X) all X, unsigned_plus A(left)=sx -> all X (A:2231-2242)");
    a8 := v("00000001"); r8 := a8 + sh; cv8(r8, "00000010", "add vec+sh (H = 1, tbl_BINARY A:217)");
    a8 := v("00000000"); r8 := a8 - s1; cv8(r8, "11111111", "sub vec-s1 0-1: 9-bit minus, CONV_UNSIGNED low 8 (A:1009-1017)");
    a8 := v("00000000"); r8 := s1 - a8; cv8(r8, "00000001", "sub s1-vec (A:1020-1028)");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
