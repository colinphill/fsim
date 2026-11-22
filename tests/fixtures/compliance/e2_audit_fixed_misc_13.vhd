-- fsim: top=e2_audit_fixed_misc_13(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: the matching equality operators ?= and ?/=
-- (body :1788-1828, :1914-1954) with the numeric_std per-bit combination. The per-bit std_ulogic match table is the
-- ufixed operands only. IEEE 1076-2008 9.2.3 table. Expected values are derived from the cited text, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_13 is
end entity;

architecture audit of e2_audit_fixed_misc_13 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c1_a : ufixed(3 downto -2) := "011010";
    constant c1_b : ufixed(3 downto -2) := "011010";
    variable c1_u : std_ulogic;
    constant c2_a : ufixed(3 downto -2) := "011010";
    constant c2_b : ufixed(3 downto -2) := "011010";
    variable c2_u : std_ulogic;
    constant c3_a : ufixed(3 downto -2) := "011010";
    constant c3_b : ufixed(3 downto -2) := "011011";
    variable c3_u : std_ulogic;
    constant c4_a : ufixed(3 downto -2) := "011010";
    constant c4_b : ufixed(3 downto -2) := "011011";
    variable c4_u : std_ulogic;
    constant c5_a : ufixed(3 downto -2) := "000100";
    constant c5_b : ufixed(0 downto 0) := "1";
    variable c5_u : std_ulogic;
    constant c6_a : ufixed(3 downto -2) := "000100";
    constant c6_b : ufixed(0 downto 0) := "1";
    variable c6_u : std_ulogic;
    constant c7_a : ufixed(3 downto -2) := "000100";
    constant c7_b : ufixed(0 downto 0) := "0";
    variable c7_u : std_ulogic;
    constant c8_a : ufixed(3 downto -2) := "000100";
    constant c8_b : ufixed(0 downto 0) := "0";
    variable c8_u : std_ulogic;
    constant c9_a : ufixed(3 downto -2) := "01X010";
    constant c9_b : ufixed(3 downto -2) := "011010";
    variable c9_u : std_ulogic;
    constant c10_a : ufixed(3 downto -2) := "01X010";
    constant c10_b : ufixed(3 downto -2) := "011010";
    variable c10_u : std_ulogic;
    constant c11_a : ufixed(3 downto -2) := "0U1010";
    constant c11_b : ufixed(3 downto -2) := "011010";
    variable c11_u : std_ulogic;
    constant c12_a : ufixed(3 downto -2) := "0U1010";
    constant c12_b : ufixed(3 downto -2) := "011010";
    variable c12_u : std_ulogic;
    constant c13_a : ufixed(3 downto -2) := "0Z1010";
    constant c13_b : ufixed(3 downto -2) := "0Z1010";
    variable c13_u : std_ulogic;
    constant c14_a : ufixed(3 downto -2) := "0Z1010";
    constant c14_b : ufixed(3 downto -2) := "0Z1010";
    variable c14_u : std_ulogic;
    constant c15_a : ufixed(3 downto -2) := "01LH10";
    constant c15_b : ufixed(3 downto -2) := "010110";
    variable c15_u : std_ulogic;
    constant c16_a : ufixed(3 downto -2) := "01LH10";
    constant c16_b : ufixed(3 downto -2) := "010110";
    variable c16_u : std_ulogic;
    constant c17_a : ufixed(3 downto -2) := "0-1010";
    constant c17_b : ufixed(3 downto -2) := "011010";
    variable c17_u : std_ulogic;
    constant c18_a : ufixed(3 downto -2) := "0-1010";
    constant c18_b : ufixed(3 downto -2) := "011010";
    variable c18_u : std_ulogic;
    constant c19_a : ufixed(3 downto -2) := "0-1010";
    constant c19_b : ufixed(3 downto -2) := "011011";
    variable c19_u : std_ulogic;
    constant c20_a : ufixed(3 downto -2) := "0-1010";
    constant c20_b : ufixed(3 downto -2) := "011011";
    variable c20_u : std_ulogic;
    constant c21_a : ufixed(3 downto -2) := "0X1010";
    constant c21_b : ufixed(3 downto -2) := "011011";
    variable c21_u : std_ulogic;
    constant c22_a : ufixed(3 downto -2) := "0X1010";
    constant c22_b : ufixed(3 downto -2) := "011011";
    variable c22_u : std_ulogic;
    constant c23_a : ufixed(3 downto -2) := "1X1010";
    constant c23_b : ufixed(3 downto -2) := "0X1010";
    variable c23_u : std_ulogic;
    constant c24_a : ufixed(3 downto -2) := "1X1010";
    constant c24_b : ufixed(3 downto -2) := "0X1010";
    variable c24_u : std_ulogic;
    constant c25_a : ufixed(3 downto -2) := "0U10X0";
    constant c25_b : ufixed(3 downto -2) := "011010";
    variable c25_u : std_ulogic;
    constant c26_a : ufixed(3 downto -2) := "0U10X0";
    constant c26_b : ufixed(3 downto -2) := "011010";
    variable c26_u : std_ulogic;
    constant c27_a : ufixed(3 downto -2) := "01101W";
    constant c27_b : ufixed(3 downto -2) := "011010";
    variable c27_u : std_ulogic;
    constant c28_a : ufixed(3 downto -2) := "01101W";
    constant c28_b : ufixed(3 downto -2) := "011010";
    variable c28_u : std_ulogic;
    constant c29_a : ufixed(3 downto 0) := "1111";
    constant c29_b : ufixed(7 downto 0) := "00001111";
    variable c29_u : std_ulogic;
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
    -- case 1: ufixed(3 downto -2)="011010" ?= ufixed(3 downto -2)="011010" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c1_u := c1_a ?= c1_b;
    chku(c1_u, '1', "case 1 ufixed equal same range ?=");
    -- case 2: ufixed(3 downto -2)="011010" ?/= ufixed(3 downto -2)="011010" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c2_u := c2_a ?/= c2_b;
    chku(c2_u, '0', "case 2 ufixed equal same range ?/=");
    -- case 3: ufixed(3 downto -2)="011010" ?= ufixed(3 downto -2)="011011" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c3_u := c3_a ?= c3_b;
    chku(c3_u, '0', "case 3 ufixed differ in the last bit ?=");
    -- case 4: ufixed(3 downto -2)="011010" ?/= ufixed(3 downto -2)="011011" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c4_u := c4_a ?/= c4_b;
    chku(c4_u, '1', "case 4 ufixed differ in the last bit ?/=");
    -- case 5: ufixed(3 downto -2)="000100" ?= ufixed(0 downto 0)="1" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c5_u := c5_a ?= c5_b;
    chku(c5_u, '1', "case 5 ufixed equal different ranges ?=");
    -- case 6: ufixed(3 downto -2)="000100" ?/= ufixed(0 downto 0)="1" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c6_u := c6_a ?/= c6_b;
    chku(c6_u, '0', "case 6 ufixed equal different ranges ?/=");
    -- case 7: ufixed(3 downto -2)="000100" ?= ufixed(0 downto 0)="0" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c7_u := c7_a ?= c7_b;
    chku(c7_u, '0', "case 7 ufixed different ranges differ ?=");
    -- case 8: ufixed(3 downto -2)="000100" ?/= ufixed(0 downto 0)="0" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c8_u := c8_a ?/= c8_b;
    chku(c8_u, '1', "case 8 ufixed different ranges differ ?/=");
    -- case 9: ufixed(3 downto -2)="01X010" ?= ufixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c9_u := c9_a ?= c9_b;
    chku(c9_u, 'X', "case 9 ufixed X in one operand ?=");
    -- case 10: ufixed(3 downto -2)="01X010" ?/= ufixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c10_u := c10_a ?/= c10_b;
    chku(c10_u, 'X', "case 10 ufixed X in one operand ?/=");
    -- case 11: ufixed(3 downto -2)="0U1010" ?= ufixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c11_u := c11_a ?= c11_b;
    chku(c11_u, 'U', "case 11 ufixed U in one operand ?=");
    -- case 12: ufixed(3 downto -2)="0U1010" ?/= ufixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c12_u := c12_a ?/= c12_b;
    chku(c12_u, 'U', "case 12 ufixed U in one operand ?/=");
    -- case 13: ufixed(3 downto -2)="0Z1010" ?= ufixed(3 downto -2)="0Z1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c13_u := c13_a ?= c13_b;
    chku(c13_u, 'X', "case 13 ufixed Z both sides ?=");
    -- case 14: ufixed(3 downto -2)="0Z1010" ?/= ufixed(3 downto -2)="0Z1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c14_u := c14_a ?/= c14_b;
    chku(c14_u, 'X', "case 14 ufixed Z both sides ?/=");
    -- case 15: ufixed(3 downto -2)="01LH10" ?= ufixed(3 downto -2)="010110" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c15_u := c15_a ?= c15_b;
    chku(c15_u, '1', "case 15 ufixed L H match 0 1 ?=");
    -- case 16: ufixed(3 downto -2)="01LH10" ?/= ufixed(3 downto -2)="010110" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c16_u := c16_a ?/= c16_b;
    chku(c16_u, '0', "case 16 ufixed L H match 0 1 ?/=");
    -- case 17: ufixed(3 downto -2)="0-1010" ?= ufixed(3 downto -2)="011010" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c17_u := c17_a ?= c17_b;
    chku(c17_u, '1', "case 17 ufixed dash matches anything ?=");
    -- case 18: ufixed(3 downto -2)="0-1010" ?/= ufixed(3 downto -2)="011010" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c18_u := c18_a ?/= c18_b;
    chku(c18_u, '0', "case 18 ufixed dash matches anything ?/=");
    -- case 19: ufixed(3 downto -2)="0-1010" ?= ufixed(3 downto -2)="011011" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c19_u := c19_a ?= c19_b;
    chku(c19_u, '0', "case 19 ufixed dash and a differing bit ?=");
    -- case 20: ufixed(3 downto -2)="0-1010" ?/= ufixed(3 downto -2)="011011" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c20_u := c20_a ?/= c20_b;
    chku(c20_u, '1', "case 20 ufixed dash and a differing bit ?/=");
    -- case 21: ufixed(3 downto -2)="0X1010" ?= ufixed(3 downto -2)="011011" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c21_u := c21_a ?= c21_b;
    chku(c21_u, 'X', "case 21 ufixed X above a differing bit gives X ?=");
    -- case 22: ufixed(3 downto -2)="0X1010" ?/= ufixed(3 downto -2)="011011" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c22_u := c22_a ?/= c22_b;
    chku(c22_u, 'X', "case 22 ufixed X above a differing bit gives X ?/=");
    -- case 23: ufixed(3 downto -2)="1X1010" ?= ufixed(3 downto -2)="0X1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c23_u := c23_a ?= c23_b;
    chku(c23_u, 'X', "case 23 ufixed differing bit above X gives X ?=");
    -- case 24: ufixed(3 downto -2)="1X1010" ?/= ufixed(3 downto -2)="0X1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c24_u := c24_a ?/= c24_b;
    chku(c24_u, 'X', "case 24 ufixed differing bit above X gives X ?/=");
    -- case 25: ufixed(3 downto -2)="0U10X0" ?= ufixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c25_u := c25_a ?= c25_b;
    chku(c25_u, 'U', "case 25 ufixed U above X gives U ?=");
    -- case 26: ufixed(3 downto -2)="0U10X0" ?/= ufixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c26_u := c26_a ?/= c26_b;
    chku(c26_u, 'U', "case 26 ufixed U above X gives U ?/=");
    -- case 27: ufixed(3 downto -2)="01101W" ?= ufixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c27_u := c27_a ?= c27_b;
    chku(c27_u, 'X', "case 27 ufixed W in the low bit ?=");
    -- case 28: ufixed(3 downto -2)="01101W" ?/= ufixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c28_u := c28_a ?/= c28_b;
    chku(c28_u, 'X', "case 28 ufixed W in the low bit ?/=");
    -- case 29: ufixed(3 downto 0)="1111" ?= ufixed(7 downto 0)="00001111" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c29_u := c29_a ?= c29_b;
    chku(c29_u, '1', "case 29 ufixed zero extension 15 vs 15 ?=");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
