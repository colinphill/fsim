-- fsim: top=e2_audit_synopsys_misc_6(test) std=1993
-- SPDX-License-Identifier: Apache-2.0
--
-- BD2 E2 D-a2 audit: Synopsys STD_LOGIC_TEXTIO (third_party/synopsys-ieee/
-- std_logic_textio.vhdl, 1993 edition; T:<line> = that file).  Audited: READ,
-- WRITE, HREAD, HWRITE, OREAD, OWRITE on STD_ULOGIC / STD_ULOGIC_VECTOR /
-- STD_LOGIC_VECTOR, good and bad reads, leftover line text, justification.
-- fsim has no native lowering for these subprograms (the lead implements
-- them); every expected value is read from the body:
--  * READ scalar/vector skip ' ', CR and HT only (T:95-98, T:117-120), accept
--    the nine upper-case STD_ULOGIC characters only (T:85-87: 'x' is ERROR),
--    and on a bad character return all 'U' with GOOD false (T:100-102,
--    T:122-126).  The vector reader reads its first character after the
--    skipping, then the other length-1 characters as one string with no
--    skipping (T:128), so an embedded blank is a bad character.
--  * WRITE maps each element through "UX01ZWLH-" and writes the string with
--    JUSTIFIED and FIELD (T:201-217, T:234-238).
--  * HREAD/OREAD of a vector read length/4 (length/3) digits, 'a'-'f' accepted
--    (T:275-280); a bad digit, a short line or a length that is not a multiple
--    returns GOOD false and leaves the BIT_VECTOR unassigned, so the
--    wrappers' fresh temporary keeps its initial '0' elements and VALUE
--    becomes all '0' (T:546-558, T:590-602).  A length that is not a multiple
--    returns before reading, leaving the line untouched (T:338-341, T:481-484).
--  * HWRITE/OWRITE convert with TO_BITVECTOR (X, Z, W, U, - become '0',
--    L becomes '0', H becomes '1') and write one hex/octal digit per 4/3 bits
--    (T:372-408, T:515-543, T:560-564, T:582-586, T:604-608, T:626-630).
-- Calls that the body reports with an assertion of default severity ERROR
-- (READ of a non-STD_ULOGIC character without GOOD, odd-length HREAD without
-- GOOD) are not exercised.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_textio.all;
use std.textio.all;

entity e2_audit_synopsys_misc_6 is
end entity;

architecture test of e2_audit_synopsys_misc_6 is
  shared variable ok : boolean := true;
  function sym(x : std_ulogic) return character is
    constant t : string(1 to 9) := "UX01ZWLH-";
  begin
    return t(std_ulogic'pos(x) + 1);
  end function;
  -- the unread text of a line (a constant formal cannot be of an access type, 6.5.2: variable class)
  procedure cl(variable l : inout line; exp : string; nm : string) is
    variable r : line;
  begin
    if l = null then
      r := new string'("");
    else
      r := new string'(l.all);
    end if;
    if r.all /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_6: " & nm & " line got [" & r.all & "] expected [" & exp & "]" severity error;
    end if;
    deallocate(r);
  end procedure;
  procedure cg(got : boolean; exp : boolean; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_6: " & nm & " good got " & boolean'image(got) & " expected " & boolean'image(exp) severity error;
    end if;
  end procedure;
  procedure cs(got : std_ulogic; exp : std_ulogic; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_6: " & nm & " got " & sym(got) & " expected " & sym(exp) severity error;
    end if;
  end procedure;
  procedure cu(got : std_ulogic_vector; exp : string; nm : string) is
    variable r : string(1 to got'length);
    variable k : integer := got'left;
  begin
    for i in 1 to got'length loop
      r(i) := sym(got(k));
      if got'ascending then k := k + 1; else k := k - 1; end if;
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_6: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cl9(got : std_logic_vector; exp : string; nm : string) is
    variable r : string(1 to got'length);
    variable k : integer := got'left;
  begin
    for i in 1 to got'length loop
      r(i) := sym(got(k));
      if got'ascending then k := k + 1; else k := k - 1; end if;
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_6: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
begin
  process
    variable l : line;
    variable g : boolean;
    variable c : std_ulogic;
    variable u1 : std_ulogic_vector(0 downto 0);
    variable u3 : std_ulogic_vector(2 downto 0);
    variable u3a : std_ulogic_vector(0 to 2);
    variable u4 : std_ulogic_vector(3 downto 0);
    variable u8 : std_ulogic_vector(7 downto 0);
    variable u9 : std_ulogic_vector(8 downto 0);
    variable s4 : std_logic_vector(3 downto 0);
    variable s3 : std_logic_vector(2 downto 0);
    variable s3a : std_logic_vector(0 to 2);
    variable s6 : std_logic_vector(5 downto 0);
    variable s8 : std_logic_vector(7 downto 0);
    variable s8a : std_logic_vector(0 to 7);
    variable s12 : std_logic_vector(11 downto 0);
    variable s4a : std_logic_vector(0 to 3);
  begin
    -- ---- READ STD_ULOGIC with GOOD (T:92-107)
    l := new string'("1");
    read(l, c, g); cs(c, '1', "read scalar 1"); cg(g, true, "read scalar 1"); cl(l, "", "read scalar 1");
    l := new string'("UX01ZWLH-");
    read(l, c, g); cs(c, 'U', "read U"); cg(g, true, "read U");
    read(l, c, g); cs(c, 'X', "read X"); cg(g, true, "read X");
    read(l, c, g); cs(c, '0', "read 0"); cg(g, true, "read 0");
    read(l, c, g); cs(c, '1', "read 1"); cg(g, true, "read 1");
    read(l, c, g); cs(c, 'Z', "read Z"); cg(g, true, "read Z");
    read(l, c, g); cs(c, 'W', "read W"); cg(g, true, "read W");
    read(l, c, g); cs(c, 'L', "read L"); cg(g, true, "read L");
    read(l, c, g); cs(c, 'H', "read H"); cg(g, true, "read H");
    read(l, c, g); cs(c, '-', "read -"); cg(g, true, "read -");
    cl(l, "", "read nine symbols consumed");
    l := new string'(" " & HT & CR & "X1");
    read(l, c, g); cs(c, 'X', "read skips blank HT CR (T:95-98)"); cg(g, true, "read skip"); cl(l, "1", "read skip leaves 1");
    l := new string'(character'val(160) & "1");
    read(l, c, g); cs(c, 'U', "read: NBSP is not skipped by the body (T:97) and is an ERROR character"); cg(g, false, "read NBSP"); cl(l, "1", "read NBSP consumed one");
    l := new string'(CR & "1");
    read(l, c, g); cs(c, '1', "read skips a lone CR (T:97)"); cg(g, true, "read CR skip"); cl(l, "", "read CR skip consumed");
    l := new string'("x");
    read(l, c, g); cs(c, 'U', "read lower-case x is ERROR: value U (T:100-102)"); cg(g, false, "read lower-case x"); cl(l, "", "read lower-case consumed");
    l := new string'("QX");
    read(l, c, g); cs(c, 'U', "read Q bad: value U"); cg(g, false, "read Q"); cl(l, "X", "read Q consumed only Q");
    l := new string'("H");
    read(l, c); cs(c, 'H', "read scalar without GOOD (T:145-159)"); cl(l, "", "read scalar no good consumed");
    -- ---- READ STD_ULOGIC_VECTOR with GOOD (T:109-143)
    l := new string'("1X0");
    read(l, u3, g); cu(u3, "1X0", "read ulv 1X0"); cg(g, true, "read ulv 1X0"); cl(l, "", "read ulv consumed");
    l := new string'("  10Z-");
    read(l, u4, g); cu(u4, "10Z-", "read ulv skips leading blanks"); cg(g, true, "read ulv skip"); cl(l, "", "read ulv skip consumed");
    l := new string'("1X0 Z");
    read(l, u3, g); cu(u3, "1X0", "read ulv leaves tail"); cg(g, true, "read ulv tail"); cl(l, " Z", "read ulv tail text");
    l := new string'("UX01ZWLH-");
    read(l, u9, g); cu(u9, "UX01ZWLH-", "read ulv nine symbols"); cg(g, true, "read ulv nine");
    l := new string'("1 0");
    read(l, u3, g); cu(u3, "UUU", "read ulv with embedded blank: ' ' is ERROR (T:128-135)"); cg(g, false, "read ulv blank"); cl(l, "", "read ulv blank consumed all");
    l := new string'("Q10");
    read(l, u3, g); cu(u3, "UUU", "read ulv bad first char"); cg(g, false, "read ulv bad first"); cl(l, "10", "read ulv bad first consumed one");
    l := new string'("1Q0");
    read(l, u3, g); cu(u3, "UUU", "read ulv bad later char"); cg(g, false, "read ulv bad later"); cl(l, "", "read ulv bad later consumed all");
    l := new string'("H");
    read(l, u1, g); cu(u1, "H", "read ulv length 1 (T:112 null string)"); cg(g, true, "read ulv length 1");
    l := new string'("10X");
    read(l, u3a, g); cu(u3a, "10X", "read ulv ascending value: positional, VALUE(0)='1' (T:137-141)"); cg(g, true, "read ulv ascending");
    cs(u3a(0), '1', "read ulv ascending element 0");
    cs(u3a(2), 'X', "read ulv ascending element 2");
    l := new string'("10X");
    read(l, u3, g);
    cs(u3(2), '1', "read ulv descending: left element is the first character");
    cs(u3(0), 'X', "read ulv descending: right element is the last character");
    -- ---- READ STD_LOGIC_VECTOR (T:220-232)
    l := new string'("01ZX");
    read(l, s4, g); cl9(s4, "01ZX", "read slv 01ZX"); cg(g, true, "read slv");
    l := new string'("01QX");
    read(l, s4, g); cl9(s4, "UUUU", "read slv bad char"); cg(g, false, "read slv bad");
    l := new string'("10X");
    read(l, s3a, g); cl9(s3a, "10X", "read slv ascending"); cg(g, true, "read slv ascending");
    l := new string'("0110");
    read(l, s4);
    cl9(s4, "0110", "read slv without GOOD (T:220-225)");
    l := new string'("0110");
    read(l, u4);
    cu(u4, "0110", "read ulv without GOOD (T:162-199)");
    -- ---- WRITE (T:201-217, T:234-238)
    l := null;
    c := 'U'; write(l, c); c := 'X'; write(l, c); c := '0'; write(l, c);
    c := '1'; write(l, c); c := 'Z'; write(l, c); c := 'W'; write(l, c);
    c := 'L'; write(l, c); c := 'H'; write(l, c); c := '-'; write(l, c);
    cl(l, "UX01ZWLH-", "write nine scalars (T:204 MVL9_to_char)");
    c := 'U';
    l := null; write(l, c, RIGHT, 3); cl(l, "  U", "write scalar right 3 (T:201-205)");
    l := null; write(l, c, LEFT, 3); cl(l, "U  ", "write scalar left 3");
    c := 'Z';
    l := null; write(l, c); cl(l, "Z", "write scalar default field");
    l := null; write(l, std_ulogic'('X')); cl(l, "X", "write of a qualified STD_ULOGIC literal selects the STD_ULOGIC overload");
    l := null; write(l, std_ulogic'('U'), RIGHT, 3); cl(l, "  U", "write qualified literal right 3");
    u4 := "10XZ";
    l := null; write(l, u4); cl(l, "10XZ", "write ulv");
    l := null; write(l, u4, RIGHT, 6); cl(l, "  10XZ", "write ulv right 6");
    l := null; write(l, u4, LEFT, 6); cl(l, "10XZ  ", "write ulv left 6");
    l := null; write(l, u4, RIGHT, 2); cl(l, "10XZ", "write ulv field smaller than length does not truncate");
    u9 := "UX01ZWLH-";
    l := null; write(l, u9); cl(l, "UX01ZWLH-", "write ulv nine symbols");
    s4a := "1X0Z";
    l := null; write(l, s4a); cl(l, "1X0Z", "write slv ascending is positional (T:211-215)");
    s4 := "LHWU";
    l := null; write(l, s4); cl(l, "LHWU", "write slv LHWU");
    l := null; write(l, s4, RIGHT, 5); cl(l, " LHWU", "write slv right 5 (T:237 passes JUSTIFIED and FIELD)");
    -- ---- HWRITE (T:372-408, T:560-564, T:582-586)
    s8 := "10101111";
    l := null; hwrite(l, s8); cl(l, "AF", "hwrite slv 10101111 = AF");
    l := null; hwrite(l, s8, RIGHT, 5); cl(l, "   AF", "hwrite slv right 5");
    l := null; hwrite(l, s8, LEFT, 5); cl(l, "AF   ", "hwrite slv left 5");
    s12 := "111100001010";
    l := null; hwrite(l, s12); cl(l, "F0A", "hwrite 12 bits F0A");
    s4 := "XZ01";
    l := null; hwrite(l, s4); cl(l, "1", "hwrite XZ01: TO_BITVECTOR maps X, Z to 0 -> 0001");
    s4 := "LH10";
    l := null; hwrite(l, s4); cl(l, "6", "hwrite LH10: L=0 H=1 -> 0110");
    s4 := "WU-1";
    l := null; hwrite(l, s4); cl(l, "1", "hwrite WU-1: W, U, - map to 0 -> 0001");
    u8 := "00111100";
    l := null; hwrite(l, u8); cl(l, "3C", "hwrite ulv 3C (T:560-564)");
    u4 := "1001";
    l := null; hwrite(l, u4); cl(l, "9", "hwrite ulv 9");
    s8 := "00000000";
    l := null; hwrite(l, s8); cl(l, "00", "hwrite zero");
    s8a := "11110000";
    l := null; hwrite(l, s8a); cl(l, "F0", "hwrite ascending is positional (T:376)");
    -- ---- HREAD (T:291-369, T:546-558, T:568-580)
    l := new string'("AF");
    hread(l, s8, g); cl9(s8, "10101111", "hread AF"); cg(g, true, "hread AF"); cl(l, "", "hread AF consumed");
    l := new string'("af");
    hread(l, s8, g); cl9(s8, "10101111", "hread lower-case af (T:275-280)"); cg(g, true, "hread af");
    l := new string'("  3C");
    hread(l, s8, g); cl9(s8, "00111100", "hread skips blanks"); cg(g, true, "hread skip");
    l := new string'("AF 12");
    hread(l, s8, g); cl9(s8, "10101111", "hread leaves tail"); cg(g, true, "hread tail"); cl(l, " 12", "hread tail text");
    l := new string'("A");
    hread(l, s4, g); cl9(s4, "1010", "hread 4 bits one digit (T:296 null string)"); cg(g, true, "hread 4 bits");
    l := new string'("5A");
    hread(l, u8, g); cu(u8, "01011010", "hread ulv 5A (T:546-551)"); cg(g, true, "hread ulv");
    l := new string'("F0A");
    hread(l, s12, g); cl9(s12, "111100001010", "hread 12 bits"); cg(g, true, "hread 12");
    l := new string'("0G");
    hread(l, s8, g); cl9(s8, "00000000", "hread bad second digit: value stays the wrapper's initial zeros (T:546-551, T:360-366)"); cg(g, false, "hread bad digit");
    l := new string'("G0");
    hread(l, s8, g); cl9(s8, "00000000", "hread bad first digit (T:348-352)"); cg(g, false, "hread bad first"); cl(l, "0", "hread bad first consumed one");
    l := new string'("1F");
    hread(l, s6, g); cl9(s6, "000000", "hread 6 bits not a multiple of 4: GOOD false (T:338-341)"); cg(g, false, "hread odd length"); cl(l, "1F", "hread odd length leaves the line untouched");
    l := new string'("A");
    hread(l, s8, g); cl9(s8, "00000000", "hread short line: read(L, s, ok) false (T:354-357)"); cg(g, false, "hread short line");
    l := new string'("1A");
    hread(l, s8a, g); cl9(s8a, "00011010", "hread ascending value: positional (T:328)"); cg(g, true, "hread ascending");
    l := new string'("12");
    hread(l, s8); cl9(s8, "00010010", "hread without GOOD (T:568-573)");
    -- ---- OWRITE (T:515-543, T:604-608, T:626-630)
    s6 := "101111";
    l := null; owrite(l, s6); cl(l, "57", "owrite 101111 = 57");
    l := null; owrite(l, s6, LEFT, 4); cl(l, "57  ", "owrite left 4");
    l := null; owrite(l, s6, RIGHT, 4); cl(l, "  57", "owrite right 4");
    s6 := "XZ0111";
    l := null; owrite(l, s6); cl(l, "07", "owrite XZ0111: X, Z map to 0 -> 000 111");
    s6 := "LH0HLH";
    l := null; owrite(l, s6); cl(l, "25", "owrite LH0HLH: 010 101 (T:530)");
    u9 := "001010011";
    l := null; owrite(l, u9); cl(l, "123", "owrite ulv 001 010 011 (T:604-608)");
    s3 := "111";
    l := null; owrite(l, s3); cl(l, "7", "owrite 3 bits");
    -- ---- OREAD (T:434-512, T:590-630)
    l := new string'("57");
    oread(l, s6, g); cl9(s6, "101111", "oread 57"); cg(g, true, "oread 57"); cl(l, "", "oread 57 consumed");
    l := new string'("  07 1");
    oread(l, s6, g); cl9(s6, "000111", "oread skips blanks"); cg(g, true, "oread skip"); cl(l, " 1", "oread tail text");
    l := new string'("7");
    oread(l, s3, g); cl9(s3, "111", "oread 3 bits one digit"); cg(g, true, "oread 3 bits");
    l := new string'("123");
    oread(l, u9, g); cu(u9, "001010011", "oread ulv 123 (T:590-595)"); cg(g, true, "oread ulv");
    l := new string'("58");
    oread(l, s6, g); cl9(s6, "000000", "oread bad digit 8: zeros (T:503-508)"); cg(g, false, "oread bad digit");
    l := new string'("85");
    oread(l, s6, g); cl9(s6, "000000", "oread bad first digit (T:491-495)"); cg(g, false, "oread bad first"); cl(l, "5", "oread bad first consumed one");
    l := new string'("17");
    oread(l, s8, g); cl9(s8, "00000000", "oread 8 bits not a multiple of 3: GOOD false (T:481-484)"); cg(g, false, "oread odd length"); cl(l, "17", "oread odd length leaves the line untouched");
    l := new string'("7");
    oread(l, s6, g); cl9(s6, "000000", "oread short line (T:497-501)"); cg(g, false, "oread short line");
    l := new string'("52");
    oread(l, s6); cl9(s6, "101010", "oread without GOOD (T:612-617)");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
