-- fsim: top=e2_audit_synopsys_misc_3(test) std=1993
-- SPDX-License-Identifier: Apache-2.0
--
-- BD2 E2 D-a2 audit: Synopsys STD_LOGIC_MISC reductions AND_REDUCE NAND_REDUCE
-- OR_REDUCE NOR_REDUCE XOR_REDUCE XNOR_REDUCE on STD_LOGIC_VECTOR and
-- STD_ULOGIC_VECTOR (third_party/synopsys-ieee/std_logic_misc-body.vhdl;
-- M:<line> = that file).  AND/OR/XOR_REDUCE fold the operator of
-- STD_LOGIC_1164 over the elements starting from '1' / '0' / '0' (M:512-521,
-- M:529-538, M:546-555 and the STD_ULOGIC_VECTOR copies M:564-573, M:581-590,
-- M:598-607); NAND/NOR/XNOR are "not" of them (M:523-527, M:540-544, M:557-561).
-- 1164 tables used: and: '0' dominates, else U beats everything, any other
-- metavalue gives X; or: '1' dominates, else U beats; xor: U beats everything,
-- then any metavalue gives X.  L and H act as 0 and 1.  The result of a null
-- array is the fold identity.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_misc.all;
entity e2_audit_synopsys_misc_3 is
end entity;

architecture test of e2_audit_synopsys_misc_3 is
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
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cb(got : boolean; exp : boolean; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_3: " & nm & " got " & boolean'image(got) & " expected " & boolean'image(exp) severity error;
    end if;
  end procedure;
  procedure ci(got : integer; exp : integer; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_3: " & nm & " got " & integer'image(got) & " expected " & integer'image(exp) severity error;
    end if;
  end procedure;
  function u(s : string) return std_ulogic_vector is
    variable r : std_ulogic_vector(s'length - 1 downto 0);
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
  procedure cs(got : std_ulogic; exp : std_ulogic; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_3: " & nm & " got " & t(std_ulogic'pos(got) + 1)
        & " expected " & t(std_ulogic'pos(exp) + 1) severity error;
    end if;
  end procedure;
begin
  process
    variable s : std_logic;
    variable nl : std_logic_vector(0 downto 1);
    variable unl : std_ulogic_vector(0 downto 1);
    variable va : std_logic_vector(0 to 3) := "1011";
  begin

    -- ---- STD_LOGIC_VECTOR overloads (M:512-561)
    s := and_reduce(v("1111")); cs(s, '1', "and_reduce 1111 (M:516-519: 1 and 1 ...)");
    s := and_reduce(v("1011")); cs(s, '0', "and_reduce 1011");
    s := and_reduce(v("11X1")); cs(s, 'X', "and_reduce 11X1: 1 and X = X");
    s := and_reduce(v("1U11")); cs(s, 'U', "and_reduce 1U11: 1 and U = U");
    s := and_reduce(v("XU1")); cs(s, 'U', "and_reduce XU1: X and U = U (1164 and table row X col U)");
    s := and_reduce(v("0U11")); cs(s, '0', "and_reduce 0U11: 0 dominates U");
    s := and_reduce(v("U011")); cs(s, '0', "and_reduce U011: U and 0 = 0");
    s := and_reduce(v("1HH1")); cs(s, '1', "and_reduce 1HH1: H acts as 1");
    s := and_reduce(v("1L11")); cs(s, '0', "and_reduce 1L11: L acts as 0");
    s := and_reduce(v("1Z11")); cs(s, 'X', "and_reduce 1Z11: Z gives X");
    s := and_reduce(v("1W11")); cs(s, 'X', "and_reduce 1W11: W gives X");
    s := and_reduce(v("1-11")); cs(s, 'X', "and_reduce 1-11: - gives X");
    s := and_reduce(v("1")); cs(s, '1', "and_reduce single 1");
    s := and_reduce(v("0")); cs(s, '0', "and_reduce single 0");
    s := nand_reduce(v("1111")); cs(s, '0', "nand_reduce 1111 (M:526: not AND_REDUCE)");
    s := nand_reduce(v("1011")); cs(s, '1', "nand_reduce 1011");
    s := nand_reduce(v("11X1")); cs(s, 'X', "nand_reduce 11X1: not X = X");
    s := nand_reduce(v("1U11")); cs(s, 'U', "nand_reduce 1U11: not U = U");
    s := or_reduce(v("0000")); cs(s, '0', "or_reduce 0000 (M:533-536)");
    s := or_reduce(v("0100")); cs(s, '1', "or_reduce 0100");
    s := or_reduce(v("0X00")); cs(s, 'X', "or_reduce 0X00: 0 or X = X");
    s := or_reduce(v("0U00")); cs(s, 'U', "or_reduce 0U00: 0 or U = U");
    s := or_reduce(v("UX1")); cs(s, '1', "or_reduce UX1: 1 dominates");
    s := or_reduce(v("1XU")); cs(s, '1', "or_reduce 1XU: 1 dominates");
    s := or_reduce(v("XU")); cs(s, 'U', "or_reduce XU: X or U = U");
    s := or_reduce(v("LLH")); cs(s, '1', "or_reduce LLH: H acts as 1");
    s := or_reduce(v("LL")); cs(s, '0', "or_reduce LL: L acts as 0");
    s := or_reduce(v("0Z00")); cs(s, 'X', "or_reduce 0Z00: Z gives X");
    s := or_reduce(v("0-00")); cs(s, 'X', "or_reduce 0-00: - gives X");
    s := nor_reduce(v("0000")); cs(s, '1', "nor_reduce 0000 (M:543)");
    s := nor_reduce(v("0100")); cs(s, '0', "nor_reduce 0100");
    s := nor_reduce(v("0W00")); cs(s, 'X', "nor_reduce 0W00: not X = X");
    s := nor_reduce(v("0U00")); cs(s, 'U', "nor_reduce 0U00");
    s := xor_reduce(v("1011")); cs(s, '1', "xor_reduce 1011: three ones (M:550-553)");
    s := xor_reduce(v("1001")); cs(s, '0', "xor_reduce 1001: two ones");
    s := xor_reduce(v("0000")); cs(s, '0', "xor_reduce 0000");
    s := xor_reduce(v("1X1")); cs(s, 'X', "xor_reduce 1X1");
    s := xor_reduce(v("1U")); cs(s, 'U', "xor_reduce 1U");
    s := xor_reduce(v("XU")); cs(s, 'U', "xor_reduce XU: X xor U = U");
    s := xor_reduce(v("LH")); cs(s, '1', "xor_reduce LH: L=0 xor H=1 = 1");
    s := xor_reduce(v("HH")); cs(s, '0', "xor_reduce HH: 1 xor 1 = 0");
    s := xor_reduce(v("1Z1")); cs(s, 'X', "xor_reduce 1Z1");
    s := xnor_reduce(v("1011")); cs(s, '0', "xnor_reduce 1011 (M:560)");
    s := xnor_reduce(v("1001")); cs(s, '1', "xnor_reduce 1001");
    s := xnor_reduce(v("1X1")); cs(s, 'X', "xnor_reduce 1X1");
    s := xnor_reduce(v("1U")); cs(s, 'U', "xnor_reduce 1U");
    -- ---- null arrays: the fold identity ('1' for and, '0' for or and xor)
    s := and_reduce(nl); cs(s, '1', "and_reduce null (M:516,520)");
    s := nand_reduce(nl); cs(s, '0', "nand_reduce null");
    s := or_reduce(nl); cs(s, '0', "or_reduce null (M:533,537)");
    s := nor_reduce(nl); cs(s, '1', "nor_reduce null");
    s := xor_reduce(nl); cs(s, '0', "xor_reduce null (M:550,554)");
    s := xnor_reduce(nl); cs(s, '1', "xnor_reduce null");
    -- ---- ascending range: the fold is range independent
    s := and_reduce(va); cs(s, '0', "and_reduce ascending range 0 to 3 (1,0,1,1)");
    s := or_reduce(va); cs(s, '1', "or_reduce ascending range");
    s := xor_reduce(va); cs(s, '1', "xor_reduce ascending range: three ones");
    -- ---- STD_ULOGIC_VECTOR overloads (M:564-613)
    s := and_reduce(u("1111")); cs(s, '1', "and_reduce ulv 1111 (M:564-573)");
    s := and_reduce(u("1X11")); cs(s, 'X', "and_reduce ulv 1X11");
    s := and_reduce(u("1U11")); cs(s, 'U', "and_reduce ulv 1U11");
    s := and_reduce(u("0U11")); cs(s, '0', "and_reduce ulv 0U11");
    s := nand_reduce(u("1111")); cs(s, '0', "nand_reduce ulv 1111 (M:575-579)");
    s := nand_reduce(u("1011")); cs(s, '1', "nand_reduce ulv 1011");
    s := or_reduce(u("0000")); cs(s, '0', "or_reduce ulv 0000 (M:581-590)");
    s := or_reduce(u("0H00")); cs(s, '1', "or_reduce ulv 0H00");
    s := or_reduce(u("0X00")); cs(s, 'X', "or_reduce ulv 0X00");
    s := nor_reduce(u("0000")); cs(s, '1', "nor_reduce ulv 0000 (M:592-596)");
    s := nor_reduce(u("1000")); cs(s, '0', "nor_reduce ulv 1000");
    s := xor_reduce(u("1011")); cs(s, '1', "xor_reduce ulv 1011 (M:598-607)");
    s := xor_reduce(u("1U")); cs(s, 'U', "xor_reduce ulv 1U");
    s := xnor_reduce(u("1011")); cs(s, '0', "xnor_reduce ulv 1011 (M:609-613)");
    s := xnor_reduce(u("1001")); cs(s, '1', "xnor_reduce ulv 1001");
    s := and_reduce(unl); cs(s, '1', "and_reduce ulv null");
    s := or_reduce(unl); cs(s, '0', "or_reduce ulv null");
    s := xor_reduce(unl); cs(s, '0', "xor_reduce ulv null");
    s := nand_reduce(unl); cs(s, '0', "nand_reduce ulv null");
    s := nor_reduce(unl); cs(s, '1', "nor_reduce ulv null");
    s := xnor_reduce(unl); cs(s, '1', "xnor_reduce ulv null");

    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
