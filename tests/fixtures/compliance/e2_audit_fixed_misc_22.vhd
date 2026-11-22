-- fsim: top=e2_audit_fixed_misc_22(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: FROM_STRING / FROM_BSTRING / FROM_HSTRING /
-- FROM_OSTRING (and their aliases) (body :6092-6376) with READ/HREAD/OREAD. Expected values are derived from the body text
-- sfixed results only. cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_22 is
end entity;

architecture audit of e2_audit_fixed_misc_22 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    variable c23_r : sfixed(3 downto -2);
    variable c23_v : std_ulogic_vector(5 downto 0);
    variable c24_r : sfixed(3 downto -2);
    variable c24_v : std_ulogic_vector(5 downto 0);
    variable c25_r : sfixed(3 downto -2);
    variable c25_v : std_ulogic_vector(5 downto 0);
    variable c26_r : sfixed(3 downto -2);
    variable c26_v : std_ulogic_vector(5 downto 0);
    variable c27_r : sfixed(3 downto -2);
    variable c27_v : std_ulogic_vector(5 downto 0);
    variable c28_r : sfixed(3 downto -2);
    variable c28_v : std_ulogic_vector(5 downto 0);
    variable c29_r : sfixed(3 downto -2);
    variable c29_v : std_ulogic_vector(5 downto 0);
    variable c30_r : sfixed(1 downto -1);
    variable c30_v : std_ulogic_vector(2 downto 0);
    variable c31_r : sfixed(7 downto 4);
    variable c31_v : std_ulogic_vector(3 downto 0);
    variable c32_r : sfixed(3 downto -2);
    variable c32_v : std_ulogic_vector(5 downto 0);
    constant c32_s : sfixed(3 downto -2) := "000000";
    variable c33_r : sfixed(3 downto -2);
    variable c33_v : std_ulogic_vector(5 downto 0);
    variable c34_r : sfixed(4 downto -3);
    variable c34_v : std_ulogic_vector(7 downto 0);
    variable c35_r : sfixed(3 downto -4);
    variable c35_v : std_ulogic_vector(7 downto 0);
    variable c36_r : sfixed(5 downto -3);
    variable c36_v : std_ulogic_vector(8 downto 0);
    variable c37_r : sfixed(3 downto -2);
    variable c37_v : std_ulogic_vector(5 downto 0);
    variable c38_r : sfixed(3 downto -2);
    variable c38_v : std_ulogic_vector(5 downto 0);
    variable c39_r : sfixed(7 downto 0);
    variable c39_v : std_ulogic_vector(7 downto 0);
    variable c40_r : sfixed(3 downto -2);
    variable c40_v : std_ulogic_vector(5 downto 0);
    variable c41_r : sfixed(3 downto -2);
    variable c41_v : std_ulogic_vector(5 downto 0);
    variable c42_r : sfixed(3 downto -2);
    variable c42_v : std_ulogic_vector(5 downto 0);
    variable c43_r : sfixed(3 downto -2);
    variable c43_v : std_ulogic_vector(5 downto 0);
    constant c43_s : sfixed(3 downto -2) := "000000";
    variable c44_r : sfixed(3 downto -2);
    variable c44_v : std_ulogic_vector(5 downto 0);
    constant c44_s : sfixed(3 downto -2) := "000000";
    variable c45_r : sfixed(3 downto -2);
    variable c45_v : std_ulogic_vector(5 downto 0);
    variable c46_r : sfixed(3 downto -2);
    variable c46_v : std_ulogic_vector(5 downto 0);
    constant c47_z : sfixed(3 downto 0) := "0000";
    variable c47_q : boolean;
    variable c48_r : sfixed(5 downto 0);
    variable c48_v : std_ulogic_vector(5 downto 0);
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
    -- case 23: from_string("011010", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c23_r := from_string("011010", 3, -2);
    c23_v(5) := c23_r(3); c23_v(4) := c23_r(2); c23_v(3) := c23_r(1); c23_v(2) := c23_r(0); c23_v(1) := c23_r(-1); c23_v(0) := c23_r(-2);
    chkv(c23_v, "011010", "case 23 sfixed binary no point");
    -- case 24: from_string("0110.10", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c24_r := from_string("0110.10", 3, -2);
    c24_v(5) := c24_r(3); c24_v(4) := c24_r(2); c24_v(3) := c24_r(1); c24_v(2) := c24_r(0); c24_v(1) := c24_r(-1); c24_v(0) := c24_r(-2);
    chkv(c24_v, "011010", "case 24 sfixed binary with point");
    -- case 25: from_string("01_10.1_0", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c25_r := from_string("01_10.1_0", 3, -2);
    c25_v(5) := c25_r(3); c25_v(4) := c25_r(2); c25_v(3) := c25_r(1); c25_v(2) := c25_r(0); c25_v(1) := c25_r(-1); c25_v(0) := c25_r(-2);
    chkv(c25_v, "011010", "case 25 sfixed binary with underscores");
    -- case 26: from_string("01X0.Z1", 3, -2) = "01X0Z1" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c26_r := from_string("01X0.Z1", 3, -2);
    c26_v(5) := c26_r(3); c26_v(4) := c26_r(2); c26_v(3) := c26_r(1); c26_v(2) := c26_r(0); c26_v(1) := c26_r(-1); c26_v(0) := c26_r(-2);
    chkv(c26_v, "01X0Z1", "case 26 sfixed binary metavalues");
    -- case 27: from_string("0UW0.L-", 3, -2) = "0UW0L-" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c27_r := from_string("0UW0.L-", 3, -2);
    c27_v(5) := c27_r(3); c27_v(4) := c27_r(2); c27_v(3) := c27_r(1); c27_v(2) := c27_r(0); c27_v(1) := c27_r(-1); c27_v(0) := c27_r(-2);
    chkv(c27_v, "0UW0L-", "case 27 sfixed binary U W L dash");
    -- case 28: from_bstring("0110.10", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0 (alias from_bstring)
    c28_r := from_bstring("0110.10", 3, -2);
    c28_v(5) := c28_r(3); c28_v(4) := c28_r(2); c28_v(3) := c28_r(1); c28_v(2) := c28_r(0); c28_v(1) := c28_r(-1); c28_v(0) := c28_r(-2);
    chkv(c28_v, "011010", "case 28 sfixed from_bstring alias");
    -- case 29: from_binary_string("0110.10", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0 (alias from_binary_string)
    c29_r := from_binary_string("0110.10", 3, -2);
    c29_v(5) := c29_r(3); c29_v(4) := c29_r(2); c29_v(3) := c29_r(1); c29_v(2) := c29_r(0); c29_v(1) := c29_r(-1); c29_v(0) := c29_r(-2);
    chkv(c29_v, "011010", "case 29 sfixed from_binary_string alias");
    -- case 30: from_string("10.1", 1, -1) = "101" (sfixed(1 downto -1))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c30_r := from_string("10.1", 1, -1);
    c30_v(2) := c30_r(1); c30_v(1) := c30_r(0); c30_v(0) := c30_r(-1);
    chkv(c30_v, "101", "case 30 sfixed binary 2.1 short");
    -- case 31: from_string("1001", 7, 4) = "1001" (sfixed(7 downto 4))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c31_r := from_string("1001", 7, 4);
    c31_v(3) := c31_r(7); c31_v(2) := c31_r(6); c31_v(1) := c31_r(5); c31_v(0) := c31_r(4);
    chkv(c31_v, "1001", "case 31 sfixed binary positive low index");
    -- case 32: from_string("0110.10", c32_s) = "011010" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0; size_res form :6210-6216 / :6234-6240
    c32_r := from_string("0110.10", c32_s);
    c32_v(5) := c32_r(3); c32_v(4) := c32_r(2); c32_v(3) := c32_r(1); c32_v(2) := c32_r(0); c32_v(1) := c32_r(-1); c32_v(0) := c32_r(-2);
    chkv(c32_v, "011010", "case 32 sfixed size_res form");
    -- case 33: from_string("0110.10") = "011010" (sfixed(3 downto -2))
    -- body :6314-6322 from_string(bstring): calculate_string_boundry :6262-6310 gives the bounds from the "." position, then from_string(bstring, left, right)
    c33_r := from_string("0110.10");
    c33_v(5) := c33_r(3); c33_v(4) := c33_r(2); c33_v(3) := c33_r(1); c33_v(2) := c33_r(0); c33_v(1) := c33_r(-1); c33_v(0) := c33_r(-2);
    chkv(c33_v, "011010", "case 33 sfixed one-argument form bounds from the point");
    -- case 34: from_string("10110.011") = "10110011" (sfixed(4 downto -3))
    -- body :6314-6322 from_string(bstring): calculate_string_boundry :6262-6310 gives the bounds from the "." position, then from_string(bstring, left, right)
    c34_r := from_string("10110.011");
    c34_v(7) := c34_r(4); c34_v(6) := c34_r(3); c34_v(5) := c34_r(2); c34_v(4) := c34_r(1); c34_v(3) := c34_r(0); c34_v(2) := c34_r(-1); c34_v(1) := c34_r(-2); c34_v(0) := c34_r(-3);
    chkv(c34_v, "10110011", "case 34 sfixed one-argument form 5.3");
    -- case 35: from_hstring("6.8") = "01101000" (sfixed(3 downto -4))
    -- body :6338-6346 from_hstring(hstring) : bounds (3,-4) from calculate_string_boundry (l=0,r=-1 times 4)
    c35_r := from_hstring("6.8");
    c35_v(7) := c35_r(3); c35_v(6) := c35_r(2); c35_v(5) := c35_r(1); c35_v(4) := c35_r(0); c35_v(3) := c35_r(-1); c35_v(2) := c35_r(-2); c35_v(1) := c35_r(-3); c35_v(0) := c35_r(-4);
    chkv(c35_v, "01101000", "case 35 sfixed one-argument hstring");
    -- case 36: from_ostring("06.4") = "000110100" (sfixed(5 downto -3))
    -- body :6328-6336 from_ostring(ostring): bounds (1,-1) -> (5,-3)
    c36_r := from_ostring("06.4");
    c36_v(8) := c36_r(5); c36_v(7) := c36_r(4); c36_v(6) := c36_r(3); c36_v(5) := c36_r(2); c36_v(4) := c36_r(1); c36_v(3) := c36_r(0); c36_v(2) := c36_r(-1); c36_v(1) := c36_r(-2); c36_v(0) := c36_r(-3);
    chkv(c36_v, "000110100", "case 36 sfixed one-argument ostring");
    -- case 37: from_hstring("6.8", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped
    c37_r := from_hstring("6.8", 3, -2);
    c37_v(5) := c37_r(3); c37_v(4) := c37_r(2); c37_v(3) := c37_r(1); c37_v(2) := c37_r(0); c37_v(1) := c37_r(-1); c37_v(0) := c37_r(-2);
    chkv(c37_v, "011010", "case 37 sfixed hex with point");
    -- case 38: from_hex_string("6.8", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped (alias from_hex_string)
    c38_r := from_hex_string("6.8", 3, -2);
    c38_v(5) := c38_r(3); c38_v(4) := c38_r(2); c38_v(3) := c38_r(1); c38_v(2) := c38_r(0); c38_v(1) := c38_r(-1); c38_v(0) := c38_r(-2);
    chkv(c38_v, "011010", "case 38 sfixed from_hex_string alias");
    -- case 39: from_hstring("1A", 7, 0) = "00011010" (sfixed(7 downto 0))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped
    c39_r := from_hstring("1A", 7, 0);
    c39_v(7) := c39_r(7); c39_v(6) := c39_r(6); c39_v(5) := c39_r(5); c39_v(4) := c39_r(4); c39_v(3) := c39_r(3); c39_v(2) := c39_r(2); c39_v(1) := c39_r(1); c39_v(0) := c39_r(0);
    chkv(c39_v, "00011010", "case 39 sfixed hex no point");
    -- case 40: from_hstring("X.8", 3, -2) = "UUUUUU" (sfixed(3 downto -2)); verified on xsim against the vendored body
    -- sfixed HREAD :5835-5865: VALUE := all 'U' first; the sign check needs slv(VALUE'high-lbv) = '0' or '1', here 'X' -> GOOD false,
    -- VALUE stays all 'U'; from_hstring :6190-6207 reports "Bad string" (severity error) and returns it
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped; Char2QuadBits 'X' -> XXXX
    c40_r := from_hstring("X.8", 3, -2);
    c40_v(5) := c40_r(3); c40_v(4) := c40_r(2); c40_v(3) := c40_r(1); c40_v(2) := c40_r(0); c40_v(1) := c40_r(-1); c40_v(0) := c40_r(-2);
    chkv(c40_v, "UUUUUU", "case 40 sfixed hex metavalue");
    -- case 41: from_ostring("06.4", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6114-6131 from_ostring -> OREAD (ufixed :5475-5503): obv = ((max(3,high+1)+2)/3)*3-1, lbv = ((min(0,low)-2)/3)*3; octal digits fill slv, bits beyond VALUE dropped
    c41_r := from_ostring("06.4", 3, -2);
    c41_v(5) := c41_r(3); c41_v(4) := c41_r(2); c41_v(3) := c41_r(1); c41_v(2) := c41_r(0); c41_v(1) := c41_r(-1); c41_v(0) := c41_r(-2);
    chkv(c41_v, "011010", "case 41 sfixed octal with point");
    -- case 42: from_octal_string("06.4", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6114-6131 from_ostring -> OREAD (ufixed :5475-5503): obv = ((max(3,high+1)+2)/3)*3-1, lbv = ((min(0,low)-2)/3)*3; octal digits fill slv, bits beyond VALUE dropped (alias from_octal_string)
    c42_r := from_octal_string("06.4", 3, -2);
    c42_v(5) := c42_r(3); c42_v(4) := c42_r(2); c42_v(3) := c42_r(1); c42_v(2) := c42_r(0); c42_v(1) := c42_r(-1); c42_v(0) := c42_r(-2);
    chkv(c42_v, "011010", "case 42 sfixed from_octal_string alias");
    -- case 43: from_hstring("6.8", c43_s) = "011010" (sfixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped; size_res form :6226-6232 / :6368-6376
    c43_r := from_hstring("6.8", c43_s);
    c43_v(5) := c43_r(3); c43_v(4) := c43_r(2); c43_v(3) := c43_r(1); c43_v(2) := c43_r(0); c43_v(1) := c43_r(-1); c43_v(0) := c43_r(-2);
    chkv(c43_v, "011010", "case 43 sfixed hstring size_res form");
    -- case 44: from_ostring("06.4", c44_s) = "011010" (sfixed(3 downto -2))
    -- body :6114-6131 from_ostring -> OREAD (ufixed :5475-5503): obv = ((max(3,high+1)+2)/3)*3-1, lbv = ((min(0,low)-2)/3)*3; octal digits fill slv, bits beyond VALUE dropped; size_res form :6218-6224 / :6358-6366
    c44_r := from_ostring("06.4", c44_s);
    c44_v(5) := c44_r(3); c44_v(4) := c44_r(2); c44_v(3) := c44_r(1); c44_v(2) := c44_r(0); c44_v(1) := c44_r(-1); c44_v(0) := c44_r(-2);
    chkv(c44_v, "011010", "case 44 sfixed ostring size_res form");
    -- case 45: from_hstring("E.8", 3, -2) = "111010" (sfixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped; sign bits of the extra bits agree (:5806-5810)
    c45_r := from_hstring("E.8", 3, -2);
    c45_v(5) := c45_r(3); c45_v(4) := c45_r(2); c45_v(3) := c45_r(1); c45_v(2) := c45_r(0); c45_v(1) := c45_r(-1); c45_v(0) := c45_r(-2);
    chkv(c45_v, "111010", "case 45 sfixed hex negative");
    -- case 46: from_ostring("76.4", 3, -2) = "111010" (sfixed(3 downto -2))
    -- body :6114-6131 from_ostring -> OREAD (ufixed :5475-5503): obv = ((max(3,high+1)+2)/3)*3-1, lbv = ((min(0,low)-2)/3)*3; octal digits fill slv, bits beyond VALUE dropped; "76.4" = 111110.100 sign extension of -1.5
    c46_r := from_ostring("76.4", 3, -2);
    c46_v(5) := c46_r(3); c46_v(4) := c46_r(2); c46_v(3) := c46_r(1); c46_v(2) := c46_r(0); c46_v(1) := c46_r(-1); c46_v(0) := c46_r(-2);
    chkv(c46_v, "111010", "case 46 sfixed octal negative");
    -- case 47: sfixed from_string("1110", 3, 0) = -2 is less than 0
    -- body :6152-6169 from_string(..., left, right) return UNRESOLVED_sfixed, whose "<" (:2271-2298) compares signed values: -2 < 0 is TRUE
    c47_q := (from_string("1110", 3, 0) < c47_z);
    chk(c47_q, true, "case 47 sfixed from_string(1110) < 0");
    -- case 48: sfixed resize(from_string("1110", 3, 0), 5, 0) = "111110"
    -- body :6152-6169 from_string returns sfixed -2; resize (:3395-3490, "sign extend" branch) gives 111110
    c48_r := resize(from_string("1110", 3, 0), 5, 0);
    c48_v(5) := c48_r(5); c48_v(4) := c48_r(4); c48_v(3) := c48_r(3); c48_v(2) := c48_r(2); c48_v(1) := c48_r(1); c48_v(0) := c48_r(0);
    chkv(c48_v, "111110", "case 48 sfixed resize(from_string(1110), 5, 0)");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
