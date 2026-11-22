-- fsim: top=e2_audit_fixed_misc_21(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: FROM_STRING / FROM_BSTRING / FROM_HSTRING /
-- FROM_OSTRING (and their aliases) (body :6092-6376) with READ/HREAD/OREAD. Expected values are derived from the body text
-- ufixed results only. cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_21 is
end entity;

architecture audit of e2_audit_fixed_misc_21 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    variable c1_r : ufixed(3 downto -2);
    variable c1_v : std_ulogic_vector(5 downto 0);
    variable c2_r : ufixed(3 downto -2);
    variable c2_v : std_ulogic_vector(5 downto 0);
    variable c3_r : ufixed(3 downto -2);
    variable c3_v : std_ulogic_vector(5 downto 0);
    variable c4_r : ufixed(3 downto -2);
    variable c4_v : std_ulogic_vector(5 downto 0);
    variable c5_r : ufixed(3 downto -2);
    variable c5_v : std_ulogic_vector(5 downto 0);
    variable c6_r : ufixed(3 downto -2);
    variable c6_v : std_ulogic_vector(5 downto 0);
    variable c7_r : ufixed(3 downto -2);
    variable c7_v : std_ulogic_vector(5 downto 0);
    variable c8_r : ufixed(1 downto -1);
    variable c8_v : std_ulogic_vector(2 downto 0);
    variable c9_r : ufixed(7 downto 4);
    variable c9_v : std_ulogic_vector(3 downto 0);
    variable c10_r : ufixed(3 downto -2);
    variable c10_v : std_ulogic_vector(5 downto 0);
    constant c10_s : ufixed(3 downto -2) := "000000";
    variable c11_r : ufixed(3 downto -2);
    variable c11_v : std_ulogic_vector(5 downto 0);
    variable c12_r : ufixed(4 downto -3);
    variable c12_v : std_ulogic_vector(7 downto 0);
    variable c13_r : ufixed(3 downto -4);
    variable c13_v : std_ulogic_vector(7 downto 0);
    variable c14_r : ufixed(5 downto -3);
    variable c14_v : std_ulogic_vector(8 downto 0);
    variable c15_r : ufixed(3 downto -2);
    variable c15_v : std_ulogic_vector(5 downto 0);
    variable c16_r : ufixed(3 downto -2);
    variable c16_v : std_ulogic_vector(5 downto 0);
    variable c17_r : ufixed(7 downto 0);
    variable c17_v : std_ulogic_vector(7 downto 0);
    variable c18_r : ufixed(3 downto -2);
    variable c18_v : std_ulogic_vector(5 downto 0);
    variable c19_r : ufixed(3 downto -2);
    variable c19_v : std_ulogic_vector(5 downto 0);
    variable c20_r : ufixed(3 downto -2);
    variable c20_v : std_ulogic_vector(5 downto 0);
    variable c21_r : ufixed(3 downto -2);
    variable c21_v : std_ulogic_vector(5 downto 0);
    constant c21_s : ufixed(3 downto -2) := "000000";
    variable c22_r : ufixed(3 downto -2);
    variable c22_v : std_ulogic_vector(5 downto 0);
    constant c22_s : ufixed(3 downto -2) := "000000";
    procedure chk (got, want : boolean; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & boolean'image(got) severity error;
    end procedure;
    procedure chkv (got, want : std_ulogic_vector; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & to_string(got) & " want " & to_string(want) severity error;
    end procedure;
    procedure chki (got, want : integer; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & integer'image(got) severity error;
    end procedure;
    procedure chku (got, want : std_ulogic; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & std_ulogic'image(got) severity error;
    end procedure;
    procedure chks (got, want : string; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & got severity error;
    end procedure;
  begin
    -- case 1: from_string("011010", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c1_r := from_string("011010", 3, -2);
    c1_v(5) := c1_r(3); c1_v(4) := c1_r(2); c1_v(3) := c1_r(1); c1_v(2) := c1_r(0); c1_v(1) := c1_r(-1); c1_v(0) := c1_r(-2);
    chkv(c1_v, "011010", "case 1 ufixed binary no point");
    -- case 2: from_string("0110.10", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c2_r := from_string("0110.10", 3, -2);
    c2_v(5) := c2_r(3); c2_v(4) := c2_r(2); c2_v(3) := c2_r(1); c2_v(2) := c2_r(0); c2_v(1) := c2_r(-1); c2_v(0) := c2_r(-2);
    chkv(c2_v, "011010", "case 2 ufixed binary with point");
    -- case 3: from_string("01_10.1_0", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c3_r := from_string("01_10.1_0", 3, -2);
    c3_v(5) := c3_r(3); c3_v(4) := c3_r(2); c3_v(3) := c3_r(1); c3_v(2) := c3_r(0); c3_v(1) := c3_r(-1); c3_v(0) := c3_r(-2);
    chkv(c3_v, "011010", "case 3 ufixed binary with underscores");
    -- case 4: from_string("01X0.Z1", 3, -2) = "01X0Z1" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c4_r := from_string("01X0.Z1", 3, -2);
    c4_v(5) := c4_r(3); c4_v(4) := c4_r(2); c4_v(3) := c4_r(1); c4_v(2) := c4_r(0); c4_v(1) := c4_r(-1); c4_v(0) := c4_r(-2);
    chkv(c4_v, "01X0Z1", "case 4 ufixed binary metavalues");
    -- case 5: from_string("0UW0.L-", 3, -2) = "0UW0L-" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c5_r := from_string("0UW0.L-", 3, -2);
    c5_v(5) := c5_r(3); c5_v(4) := c5_r(2); c5_v(3) := c5_r(1); c5_v(2) := c5_r(0); c5_v(1) := c5_r(-1); c5_v(0) := c5_r(-2);
    chkv(c5_v, "0UW0L-", "case 5 ufixed binary U W L dash");
    -- case 6: from_bstring("0110.10", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0 (alias from_bstring)
    c6_r := from_bstring("0110.10", 3, -2);
    c6_v(5) := c6_r(3); c6_v(4) := c6_r(2); c6_v(3) := c6_r(1); c6_v(2) := c6_r(0); c6_v(1) := c6_r(-1); c6_v(0) := c6_r(-2);
    chkv(c6_v, "011010", "case 6 ufixed from_bstring alias");
    -- case 7: from_binary_string("0110.10", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0 (alias from_binary_string)
    c7_r := from_binary_string("0110.10", 3, -2);
    c7_v(5) := c7_r(3); c7_v(4) := c7_r(2); c7_v(3) := c7_r(1); c7_v(2) := c7_r(0); c7_v(1) := c7_r(-1); c7_v(0) := c7_r(-2);
    chkv(c7_v, "011010", "case 7 ufixed from_binary_string alias");
    -- case 8: from_string("10.1", 1, -1) = "101" (ufixed(1 downto -1))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c8_r := from_string("10.1", 1, -1);
    c8_v(2) := c8_r(1); c8_v(1) := c8_r(0); c8_v(0) := c8_r(-1);
    chkv(c8_v, "101", "case 8 ufixed binary 2.1 short");
    -- case 9: from_string("1001", 7, 4) = "1001" (ufixed(7 downto 4))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c9_r := from_string("1001", 7, 4);
    c9_v(3) := c9_r(7); c9_v(2) := c9_r(6); c9_v(1) := c9_r(5); c9_v(0) := c9_r(4);
    chkv(c9_v, "1001", "case 9 ufixed binary positive low index");
    -- case 10: from_string("0110.10", c10_s) = "011010" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0; size_res form :6210-6216 / :6234-6240
    c10_r := from_string("0110.10", c10_s);
    c10_v(5) := c10_r(3); c10_v(4) := c10_r(2); c10_v(3) := c10_r(1); c10_v(2) := c10_r(0); c10_v(1) := c10_r(-1); c10_v(0) := c10_r(-2);
    chkv(c10_v, "011010", "case 10 ufixed size_res form");
    -- case 11: from_string("0110.10") = "011010" (ufixed(3 downto -2))
    -- body :6314-6322 from_string(bstring): calculate_string_boundry :6262-6310 gives the bounds from the "." position, then from_string(bstring, left, right)
    c11_r := from_string("0110.10");
    c11_v(5) := c11_r(3); c11_v(4) := c11_r(2); c11_v(3) := c11_r(1); c11_v(2) := c11_r(0); c11_v(1) := c11_r(-1); c11_v(0) := c11_r(-2);
    chkv(c11_v, "011010", "case 11 ufixed one-argument form bounds from the point");
    -- case 12: from_string("10110.011") = "10110011" (ufixed(4 downto -3))
    -- body :6314-6322 from_string(bstring): calculate_string_boundry :6262-6310 gives the bounds from the "." position, then from_string(bstring, left, right)
    c12_r := from_string("10110.011");
    c12_v(7) := c12_r(4); c12_v(6) := c12_r(3); c12_v(5) := c12_r(2); c12_v(4) := c12_r(1); c12_v(3) := c12_r(0); c12_v(2) := c12_r(-1); c12_v(1) := c12_r(-2); c12_v(0) := c12_r(-3);
    chkv(c12_v, "10110011", "case 12 ufixed one-argument form 5.3");
    -- case 13: from_hstring("6.8") = "01101000" (ufixed(3 downto -4))
    -- body :6338-6346 from_hstring(hstring) : bounds (3,-4) from calculate_string_boundry (l=0,r=-1 times 4)
    c13_r := from_hstring("6.8");
    c13_v(7) := c13_r(3); c13_v(6) := c13_r(2); c13_v(5) := c13_r(1); c13_v(4) := c13_r(0); c13_v(3) := c13_r(-1); c13_v(2) := c13_r(-2); c13_v(1) := c13_r(-3); c13_v(0) := c13_r(-4);
    chkv(c13_v, "01101000", "case 13 ufixed one-argument hstring");
    -- case 14: from_ostring("06.4") = "000110100" (ufixed(5 downto -3))
    -- body :6328-6336 from_ostring(ostring): bounds (1,-1) -> (5,-3)
    c14_r := from_ostring("06.4");
    c14_v(8) := c14_r(5); c14_v(7) := c14_r(4); c14_v(6) := c14_r(3); c14_v(5) := c14_r(2); c14_v(4) := c14_r(1); c14_v(3) := c14_r(0); c14_v(2) := c14_r(-1); c14_v(1) := c14_r(-2); c14_v(0) := c14_r(-3);
    chkv(c14_v, "000110100", "case 14 ufixed one-argument ostring");
    -- case 15: from_hstring("6.8", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped
    c15_r := from_hstring("6.8", 3, -2);
    c15_v(5) := c15_r(3); c15_v(4) := c15_r(2); c15_v(3) := c15_r(1); c15_v(2) := c15_r(0); c15_v(1) := c15_r(-1); c15_v(0) := c15_r(-2);
    chkv(c15_v, "011010", "case 15 ufixed hex with point");
    -- case 16: from_hex_string("6.8", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped (alias from_hex_string)
    c16_r := from_hex_string("6.8", 3, -2);
    c16_v(5) := c16_r(3); c16_v(4) := c16_r(2); c16_v(3) := c16_r(1); c16_v(2) := c16_r(0); c16_v(1) := c16_r(-1); c16_v(0) := c16_r(-2);
    chkv(c16_v, "011010", "case 16 ufixed from_hex_string alias");
    -- case 17: from_hstring("1A", 7, 0) = "00011010" (ufixed(7 downto 0))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped
    c17_r := from_hstring("1A", 7, 0);
    c17_v(7) := c17_r(7); c17_v(6) := c17_r(6); c17_v(5) := c17_r(5); c17_v(4) := c17_r(4); c17_v(3) := c17_r(3); c17_v(2) := c17_r(2); c17_v(1) := c17_r(1); c17_v(0) := c17_r(0);
    chkv(c17_v, "00011010", "case 17 ufixed hex no point");
    -- case 18: from_hstring("X.8", 3, -2) = "XXXX10" (ufixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped; Char2QuadBits 'X' -> XXXX
    c18_r := from_hstring("X.8", 3, -2);
    c18_v(5) := c18_r(3); c18_v(4) := c18_r(2); c18_v(3) := c18_r(1); c18_v(2) := c18_r(0); c18_v(1) := c18_r(-1); c18_v(0) := c18_r(-2);
    chkv(c18_v, "XXXX10", "case 18 ufixed hex metavalue");
    -- case 19: from_ostring("06.4", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6114-6131 from_ostring -> OREAD (ufixed :5475-5503): obv = ((max(3,high+1)+2)/3)*3-1, lbv = ((min(0,low)-2)/3)*3; octal digits fill slv, bits beyond VALUE dropped
    c19_r := from_ostring("06.4", 3, -2);
    c19_v(5) := c19_r(3); c19_v(4) := c19_r(2); c19_v(3) := c19_r(1); c19_v(2) := c19_r(0); c19_v(1) := c19_r(-1); c19_v(0) := c19_r(-2);
    chkv(c19_v, "011010", "case 19 ufixed octal with point");
    -- case 20: from_octal_string("06.4", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6114-6131 from_ostring -> OREAD (ufixed :5475-5503): obv = ((max(3,high+1)+2)/3)*3-1, lbv = ((min(0,low)-2)/3)*3; octal digits fill slv, bits beyond VALUE dropped (alias from_octal_string)
    c20_r := from_octal_string("06.4", 3, -2);
    c20_v(5) := c20_r(3); c20_v(4) := c20_r(2); c20_v(3) := c20_r(1); c20_v(2) := c20_r(0); c20_v(1) := c20_r(-1); c20_v(0) := c20_r(-2);
    chkv(c20_v, "011010", "case 20 ufixed from_octal_string alias");
    -- case 21: from_hstring("6.8", c21_s) = "011010" (ufixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped; size_res form :6226-6232 / :6368-6376
    c21_r := from_hstring("6.8", c21_s);
    c21_v(5) := c21_r(3); c21_v(4) := c21_r(2); c21_v(3) := c21_r(1); c21_v(2) := c21_r(0); c21_v(1) := c21_r(-1); c21_v(0) := c21_r(-2);
    chkv(c21_v, "011010", "case 21 ufixed hstring size_res form");
    -- case 22: from_ostring("06.4", c22_s) = "011010" (ufixed(3 downto -2))
    -- body :6114-6131 from_ostring -> OREAD (ufixed :5475-5503): obv = ((max(3,high+1)+2)/3)*3-1, lbv = ((min(0,low)-2)/3)*3; octal digits fill slv, bits beyond VALUE dropped; size_res form :6218-6224 / :6358-6366
    c22_r := from_ostring("06.4", c22_s);
    c22_v(5) := c22_r(3); c22_v(4) := c22_r(2); c22_v(3) := c22_r(1); c22_v(2) := c22_r(0); c22_v(1) := c22_r(-1); c22_v(0) := c22_r(-2);
    chkv(c22_v, "011010", "case 22 ufixed ostring size_res form");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
