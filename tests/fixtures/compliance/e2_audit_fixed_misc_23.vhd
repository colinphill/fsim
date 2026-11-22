-- fsim: top=e2_audit_fixed_misc_23(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: find_leftmost / find_rightmost, Is_Negative,
-- std_match, to_01, to_X01, to_X01Z, to_UX01 and Is_X (body :1018-1069, :2041-2065, :3236-3328). Expected values are
-- derived from the body text cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_23 is
end entity;

architecture audit of e2_audit_fixed_misc_23 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c1_a : ufixed(3 downto -2) := "011010";
    variable c1_i : integer;
    constant c2_a : ufixed(3 downto -2) := "011010";
    variable c2_i : integer;
    constant c3_a : ufixed(3 downto -2) := "011010";
    variable c3_i : integer;
    constant c4_a : ufixed(3 downto -2) := "011010";
    variable c4_i : integer;
    constant c5_a : ufixed(3 downto -2) := "011010";
    variable c5_i : integer;
    constant c6_a : ufixed(3 downto -2) := "011010";
    variable c6_i : integer;
    constant c7_a : ufixed(3 downto -2) := "011010";
    variable c7_i : integer;
    constant c8_a : ufixed(3 downto -2) := "011010";
    variable c8_i : integer;
    constant c9_a : ufixed(3 downto -2) := "000000";
    variable c9_i : integer;
    constant c10_a : ufixed(3 downto -2) := "000000";
    variable c10_i : integer;
    constant c11_a : ufixed(3 downto -2) := "00H0L0";
    variable c11_i : integer;
    constant c12_a : ufixed(3 downto -2) := "00H0L0";
    variable c12_i : integer;
    constant c13_a : ufixed(3 downto -2) := "00H0L0";
    variable c13_i : integer;
    constant c14_a : ufixed(7 downto 4) := "1001";
    variable c14_i : integer;
    constant c15_a : ufixed(-1 downto -3) := "101";
    variable c15_i : integer;
    constant c16_a : ufixed(-1 downto -3) := "000";
    variable c16_i : integer;
    constant c17_a : sfixed(3 downto 0) := "1010";
    variable c17_i : integer;
    constant c18_a : sfixed(3 downto 0) := "1010";
    variable c18_i : integer;
    constant c19_a : sfixed(3 downto 0) := "1010";
    variable c19_i : integer;
    constant c20_a : sfixed(3 downto 0) := "1010";
    variable c20_i : integer;
    constant c21_a : sfixed(3 downto 0) := "0000";
    variable c21_i : integer;
    constant c22_a : sfixed(3 downto 0) := "0000";
    variable c22_i : integer;
    constant c23_a : sfixed(3 downto -2) := "00H0L0";
    variable c23_i : integer;
    constant c24_a : sfixed(3 downto 0) := "1010";
    variable c24_q : boolean;
    constant c25_a : sfixed(3 downto 0) := "0101";
    variable c25_q : boolean;
    constant c26_a : sfixed(3 downto 0) := "H010";
    variable c26_q : boolean;
    constant c27_a : sfixed(3 downto 0) := "X010";
    variable c27_q : boolean;
    constant c28_a : sfixed(3 downto 0) := "L010";
    variable c28_q : boolean;
    constant c29_a : sfixed(3 downto -2) := "100000";
    variable c29_q : boolean;
    constant c30_a : sfixed(-1 downto -3) := "100";
    variable c30_q : boolean;
    constant c31_a : ufixed(3 downto 0) := "01-1";
    constant c31_b : ufixed(3 downto 0) := "0101";
    variable c31_q : boolean;
    constant c32_a : ufixed(3 downto 0) := "01X1";
    constant c32_b : ufixed(3 downto 0) := "0101";
    variable c32_q : boolean;
    constant c33_a : ufixed(3 downto 0) := "01H1";
    constant c33_b : ufixed(3 downto 0) := "0111";
    variable c33_q : boolean;
    constant c34_a : ufixed(3 downto 0) := "0101";
    constant c34_b : ufixed(2 downto -1) := "0101";
    variable c34_q : boolean;
    constant c35_a : ufixed(3 downto 0) := "0101";
    constant c35_b : ufixed(3 downto 0) := "0101";
    variable c35_q : boolean;
    constant c36_a : ufixed(3 downto 0) := "0U01";
    constant c36_b : ufixed(3 downto 0) := "0001";
    variable c36_q : boolean;
    constant c37_a : sfixed(3 downto 0) := "01-1";
    constant c37_b : sfixed(3 downto 0) := "0101";
    variable c37_q : boolean;
    constant c38_a : sfixed(3 downto 0) := "01X1";
    constant c38_b : sfixed(3 downto 0) := "0101";
    variable c38_q : boolean;
    constant c39_a : sfixed(3 downto 0) := "01H1";
    constant c39_b : sfixed(3 downto 0) := "0111";
    variable c39_q : boolean;
    constant c40_a : sfixed(3 downto 0) := "0101";
    constant c40_b : sfixed(2 downto -1) := "0101";
    variable c40_q : boolean;
    constant c41_a : sfixed(3 downto 0) := "0101";
    constant c41_b : sfixed(3 downto 0) := "0101";
    variable c41_q : boolean;
    constant c42_a : sfixed(3 downto 0) := "0U01";
    constant c42_b : sfixed(3 downto 0) := "0001";
    variable c42_q : boolean;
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
    -- case 1: find_leftmost(a, '1') on ufixed(3 downto -2)="011010" = 2
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1
    c1_i := find_leftmost(c1_a, '1');
    chki(c1_i, 2, "case 1 ufixed find_leftmost(011010, '1')");
    -- case 2: find_rightmost(a, '1') on ufixed(3 downto -2)="011010" = -1
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1
    c2_i := find_rightmost(c2_a, '1');
    chki(c2_i, -1, "case 2 ufixed find_rightmost(011010, '1')");
    -- case 3: find_leftmost(a, '0') on ufixed(3 downto -2)="011010" = 3
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1
    c3_i := find_leftmost(c3_a, '0');
    chki(c3_i, 3, "case 3 ufixed find_leftmost(011010, '0')");
    -- case 4: find_rightmost(a, '0') on ufixed(3 downto -2)="011010" = -2
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1
    c4_i := find_rightmost(c4_a, '0');
    chki(c4_i, -2, "case 4 ufixed find_rightmost(011010, '0')");
    -- case 5: find_leftmost(a, 'X') on ufixed(3 downto -2)="011010" = -3
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; '1' ?= 'X' is X, not '1', so no match
    c5_i := find_leftmost(c5_a, 'X');
    chki(c5_i, -3, "case 5 ufixed find_leftmost(011010, 'X')");
    -- case 6: find_rightmost(a, 'X') on ufixed(3 downto -2)="011010" = 4
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1; no match
    c6_i := find_rightmost(c6_a, 'X');
    chki(c6_i, 4, "case 6 ufixed find_rightmost(011010, 'X')");
    -- case 7: find_leftmost(a, '-') on ufixed(3 downto -2)="011010" = 3
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; '-' matches every element
    c7_i := find_leftmost(c7_a, '-');
    chki(c7_i, 3, "case 7 ufixed find_leftmost(011010, '-')");
    -- case 8: find_rightmost(a, '-') on ufixed(3 downto -2)="011010" = -2
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1; '-' matches every element
    c8_i := find_rightmost(c8_a, '-');
    chki(c8_i, -2, "case 8 ufixed find_rightmost(011010, '-')");
    -- case 9: find_leftmost(a, '1') on ufixed(3 downto -2)="000000" = -3
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; no 1
    c9_i := find_leftmost(c9_a, '1');
    chki(c9_i, -3, "case 9 ufixed find_leftmost(000000, '1')");
    -- case 10: find_rightmost(a, '1') on ufixed(3 downto -2)="000000" = 4
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1; no 1
    c10_i := find_rightmost(c10_a, '1');
    chki(c10_i, 4, "case 10 ufixed find_rightmost(000000, '1')");
    -- case 11: find_leftmost(a, '1') on ufixed(3 downto -2)="00H0L0" = 1
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; H ?= 1 is 1
    c11_i := find_leftmost(c11_a, '1');
    chki(c11_i, 1, "case 11 ufixed find_leftmost(00H0L0, '1')");
    -- case 12: find_rightmost(a, '0') on ufixed(3 downto -2)="00H0L0" = -2
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1; L ?= 0 is 1; the last element is a 0
    c12_i := find_rightmost(c12_a, '0');
    chki(c12_i, -2, "case 12 ufixed find_rightmost(00H0L0, '0')");
    -- case 13: find_rightmost(a, '1') on ufixed(3 downto -2)="00H0L0" = 1
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1; H at index 1
    c13_i := find_rightmost(c13_a, '1');
    chki(c13_i, 1, "case 13 ufixed find_rightmost(00H0L0, '1')");
    -- case 14: find_leftmost(a, '0') on ufixed(7 downto 4)="1001" = 6
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; range (7 downto 4): index 6 is the first 0
    c14_i := find_leftmost(c14_a, '0');
    chki(c14_i, 6, "case 14 ufixed find_leftmost(1001, '0')");
    -- case 15: find_rightmost(a, '1') on ufixed(-1 downto -3)="101" = -3
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1
    c15_i := find_rightmost(c15_a, '1');
    chki(c15_i, -3, "case 15 ufixed find_rightmost(101, '1')");
    -- case 16: find_leftmost(a, '1') on ufixed(-1 downto -3)="000" = -4
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; no 1: arg low - 1 = -4
    c16_i := find_leftmost(c16_a, '1');
    chki(c16_i, -4, "case 16 ufixed find_leftmost(000, '1')");
    -- case 17: find_leftmost(a, '1') on sfixed(3 downto 0)="1010" = 3
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1
    c17_i := find_leftmost(c17_a, '1');
    chki(c17_i, 3, "case 17 sfixed find_leftmost(1010, '1')");
    -- case 18: find_rightmost(a, '1') on sfixed(3 downto 0)="1010" = 1
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1
    c18_i := find_rightmost(c18_a, '1');
    chki(c18_i, 1, "case 18 sfixed find_rightmost(1010, '1')");
    -- case 19: find_leftmost(a, '0') on sfixed(3 downto 0)="1010" = 2
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1
    c19_i := find_leftmost(c19_a, '0');
    chki(c19_i, 2, "case 19 sfixed find_leftmost(1010, '0')");
    -- case 20: find_rightmost(a, '0') on sfixed(3 downto 0)="1010" = 0
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1
    c20_i := find_rightmost(c20_a, '0');
    chki(c20_i, 0, "case 20 sfixed find_rightmost(1010, '0')");
    -- case 21: find_leftmost(a, '1') on sfixed(3 downto 0)="0000" = -1
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; no 1: arg low - 1 = -1
    c21_i := find_leftmost(c21_a, '1');
    chki(c21_i, -1, "case 21 sfixed find_leftmost(0000, '1')");
    -- case 22: find_rightmost(a, '1') on sfixed(3 downto 0)="0000" = 4
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1; no 1: arg high + 1 = 4
    c22_i := find_rightmost(c22_a, '1');
    chki(c22_i, 4, "case 22 sfixed find_rightmost(0000, '1')");
    -- case 23: find_leftmost(a, '1') on sfixed(3 downto -2)="00H0L0" = 1
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; H ?= 1 is 1
    c23_i := find_leftmost(c23_a, '1');
    chki(c23_i, 1, "case 23 sfixed find_leftmost(00H0L0, '1')");
    -- case 24: Is_Negative({a}) a=sfixed(3 downto 0)"1010" = True
    -- body :1018-1025 Is_Negative: to_X01(arg(arg%high)) = 1
    c24_q := Is_Negative(c24_a);
    chk(c24_q, true, "case 24 sfixed Is_Negative(1010)");
    -- case 25: Is_Negative({a}) a=sfixed(3 downto 0)"0101" = False
    -- body :1018-1025 Is_Negative: to_X01(arg(arg%high)) = 1
    c25_q := Is_Negative(c25_a);
    chk(c25_q, false, "case 25 sfixed Is_Negative(0101)");
    -- case 26: Is_Negative({a}) a=sfixed(3 downto 0)"H010" = True
    -- body :1018-1025 Is_Negative: to_X01(arg(arg%high)) = 1; to_X01(H) = 1
    c26_q := Is_Negative(c26_a);
    chk(c26_q, true, "case 26 sfixed Is_Negative(H010)");
    -- case 27: Is_Negative({a}) a=sfixed(3 downto 0)"X010" = False
    -- body :1018-1025 Is_Negative: to_X01(arg(arg%high)) = 1; to_X01(X) = X
    c27_q := Is_Negative(c27_a);
    chk(c27_q, false, "case 27 sfixed Is_Negative(X010)");
    -- case 28: Is_Negative({a}) a=sfixed(3 downto 0)"L010" = False
    -- body :1018-1025 Is_Negative: to_X01(arg(arg%high)) = 1; to_X01(L) = 0
    c28_q := Is_Negative(c28_a);
    chk(c28_q, false, "case 28 sfixed Is_Negative(L010)");
    -- case 29: Is_Negative({a}) a=sfixed(3 downto -2)"100000" = True
    -- body :1018-1025 Is_Negative: to_X01(arg(arg%high)) = 1
    c29_q := Is_Negative(c29_a);
    chk(c29_q, true, "case 29 sfixed Is_Negative(100000)");
    -- case 30: Is_Negative({a}) a=sfixed(-1 downto -3)"100" = True
    -- body :1018-1025 Is_Negative: to_X01(arg(arg%high)) = 1; sign bit index -1
    c30_q := Is_Negative(c30_a);
    chk(c30_q, true, "case 30 sfixed Is_Negative(100)");
    -- case 31: std_match({a}, {b}) a=ufixed(3 downto 0)"01-1" = True
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; - matches anything
    c31_q := std_match(c31_a, c31_b);
    chk(c31_q, true, "case 31 ufixed std_match(01-1, 0101)");
    -- case 32: std_match({a}, {b}) a=ufixed(3 downto 0)"01X1" = False
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; X matches nothing
    c32_q := std_match(c32_a, c32_b);
    chk(c32_q, false, "case 32 ufixed std_match(01X1, 0101)");
    -- case 33: std_match({a}, {b}) a=ufixed(3 downto 0)"01H1" = True
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; H matches 1
    c33_q := std_match(c33_a, c33_b);
    chk(c33_q, true, "case 33 ufixed std_match(01H1, 0111)");
    -- case 34: std_match({a}, {b}) a=ufixed(3 downto 0)"0101" = False
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; bounds (3 downto 0) /= (2 downto -1) -> FALSE
    c34_q := std_match(c34_a, c34_b);
    chk(c34_q, false, "case 34 ufixed std_match(0101, 0101)");
    -- case 35: std_match({a}, {b}) a=ufixed(3 downto 0)"0101" = True
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning
    c35_q := std_match(c35_a, c35_b);
    chk(c35_q, true, "case 35 ufixed std_match(0101, 0101)");
    -- case 36: std_match({a}, {b}) a=ufixed(3 downto 0)"0U01" = False
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; U matches nothing but -
    c36_q := std_match(c36_a, c36_b);
    chk(c36_q, false, "case 36 ufixed std_match(0U01, 0001)");
    -- case 37: std_match({a}, {b}) a=sfixed(3 downto 0)"01-1" = True
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; - matches anything
    c37_q := std_match(c37_a, c37_b);
    chk(c37_q, true, "case 37 sfixed std_match(01-1, 0101)");
    -- case 38: std_match({a}, {b}) a=sfixed(3 downto 0)"01X1" = False
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; X matches nothing
    c38_q := std_match(c38_a, c38_b);
    chk(c38_q, false, "case 38 sfixed std_match(01X1, 0101)");
    -- case 39: std_match({a}, {b}) a=sfixed(3 downto 0)"01H1" = True
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; H matches 1
    c39_q := std_match(c39_a, c39_b);
    chk(c39_q, true, "case 39 sfixed std_match(01H1, 0111)");
    -- case 40: std_match({a}, {b}) a=sfixed(3 downto 0)"0101" = False
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; bounds (3 downto 0) /= (2 downto -1) -> FALSE
    c40_q := std_match(c40_a, c40_b);
    chk(c40_q, false, "case 40 sfixed std_match(0101, 0101)");
    -- case 41: std_match({a}, {b}) a=sfixed(3 downto 0)"0101" = True
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning
    c41_q := std_match(c41_a, c41_b);
    chk(c41_q, true, "case 41 sfixed std_match(0101, 0101)");
    -- case 42: std_match({a}, {b}) a=sfixed(3 downto 0)"0U01" = False
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; U matches nothing but -
    c42_q := std_match(c42_a, c42_b);
    chk(c42_q, false, "case 42 sfixed std_match(0U01, 0001)");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
