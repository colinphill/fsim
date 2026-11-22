-- fsim: top=e2_audit_fixed_misc_15(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: the matching equality operators ?= and ?/=
-- (body :1788-1828, :1914-1954) with the numeric_std per-bit combination. The per-bit std_ulogic match table is the
-- sfixed operands only. IEEE 1076-2008 9.2.3 table. Expected values are derived from the cited text, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_15 is
end entity;

architecture audit of e2_audit_fixed_misc_15 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c30_a : sfixed(3 downto -2) := "011010";
    constant c30_b : sfixed(3 downto -2) := "011010";
    variable c30_u : std_ulogic;
    constant c31_a : sfixed(3 downto -2) := "011010";
    constant c31_b : sfixed(3 downto -2) := "011010";
    variable c31_u : std_ulogic;
    constant c32_a : sfixed(3 downto -2) := "011010";
    constant c32_b : sfixed(3 downto -2) := "011011";
    variable c32_u : std_ulogic;
    constant c33_a : sfixed(3 downto -2) := "011010";
    constant c33_b : sfixed(3 downto -2) := "011011";
    variable c33_u : std_ulogic;
    constant c34_a : sfixed(3 downto -2) := "111100";
    constant c34_b : sfixed(0 downto 0) := "1";
    variable c34_u : std_ulogic;
    constant c35_a : sfixed(3 downto -2) := "111100";
    constant c35_b : sfixed(0 downto 0) := "1";
    variable c35_u : std_ulogic;
    constant c36_a : sfixed(3 downto -2) := "000100";
    constant c36_b : sfixed(0 downto 0) := "0";
    variable c36_u : std_ulogic;
    constant c37_a : sfixed(3 downto -2) := "000100";
    constant c37_b : sfixed(0 downto 0) := "0";
    variable c37_u : std_ulogic;
    constant c38_a : sfixed(3 downto -2) := "01X010";
    constant c38_b : sfixed(3 downto -2) := "011010";
    variable c38_u : std_ulogic;
    constant c39_a : sfixed(3 downto -2) := "01X010";
    constant c39_b : sfixed(3 downto -2) := "011010";
    variable c39_u : std_ulogic;
    constant c40_a : sfixed(3 downto -2) := "0U1010";
    constant c40_b : sfixed(3 downto -2) := "011010";
    variable c40_u : std_ulogic;
    constant c41_a : sfixed(3 downto -2) := "0U1010";
    constant c41_b : sfixed(3 downto -2) := "011010";
    variable c41_u : std_ulogic;
    constant c42_a : sfixed(3 downto -2) := "0Z1010";
    constant c42_b : sfixed(3 downto -2) := "0Z1010";
    variable c42_u : std_ulogic;
    constant c43_a : sfixed(3 downto -2) := "0Z1010";
    constant c43_b : sfixed(3 downto -2) := "0Z1010";
    variable c43_u : std_ulogic;
    constant c44_a : sfixed(3 downto -2) := "01LH10";
    constant c44_b : sfixed(3 downto -2) := "010110";
    variable c44_u : std_ulogic;
    constant c45_a : sfixed(3 downto -2) := "01LH10";
    constant c45_b : sfixed(3 downto -2) := "010110";
    variable c45_u : std_ulogic;
    constant c46_a : sfixed(3 downto -2) := "0-1010";
    constant c46_b : sfixed(3 downto -2) := "011010";
    variable c46_u : std_ulogic;
    constant c47_a : sfixed(3 downto -2) := "0-1010";
    constant c47_b : sfixed(3 downto -2) := "011010";
    variable c47_u : std_ulogic;
    constant c48_a : sfixed(3 downto -2) := "0-1010";
    constant c48_b : sfixed(3 downto -2) := "011011";
    variable c48_u : std_ulogic;
    constant c49_a : sfixed(3 downto -2) := "0-1010";
    constant c49_b : sfixed(3 downto -2) := "011011";
    variable c49_u : std_ulogic;
    constant c50_a : sfixed(3 downto -2) := "0X1010";
    constant c50_b : sfixed(3 downto -2) := "011011";
    variable c50_u : std_ulogic;
    constant c51_a : sfixed(3 downto -2) := "0X1010";
    constant c51_b : sfixed(3 downto -2) := "011011";
    variable c51_u : std_ulogic;
    constant c52_a : sfixed(3 downto -2) := "1X1010";
    constant c52_b : sfixed(3 downto -2) := "0X1010";
    variable c52_u : std_ulogic;
    constant c53_a : sfixed(3 downto -2) := "1X1010";
    constant c53_b : sfixed(3 downto -2) := "0X1010";
    variable c53_u : std_ulogic;
    constant c54_a : sfixed(3 downto -2) := "0U10X0";
    constant c54_b : sfixed(3 downto -2) := "011010";
    variable c54_u : std_ulogic;
    constant c55_a : sfixed(3 downto -2) := "0U10X0";
    constant c55_b : sfixed(3 downto -2) := "011010";
    variable c55_u : std_ulogic;
    constant c56_a : sfixed(3 downto -2) := "01101W";
    constant c56_b : sfixed(3 downto -2) := "011010";
    variable c56_u : std_ulogic;
    constant c57_a : sfixed(3 downto -2) := "01101W";
    constant c57_b : sfixed(3 downto -2) := "011010";
    variable c57_u : std_ulogic;
    constant c58_a : sfixed(3 downto 0) := "1111";
    constant c58_b : sfixed(7 downto 0) := "11111111";
    variable c58_u : std_ulogic;
    constant c59_a : sfixed(3 downto 0) := "1111";
    constant c59_b : sfixed(7 downto 0) := "00001111";
    variable c59_u : std_ulogic;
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
    -- case 30: sfixed(3 downto -2)="011010" ?= sfixed(3 downto -2)="011010" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c30_u := c30_a ?= c30_b;
    chku(c30_u, '1', "case 30 sfixed equal same range ?=");
    -- case 31: sfixed(3 downto -2)="011010" ?/= sfixed(3 downto -2)="011010" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c31_u := c31_a ?/= c31_b;
    chku(c31_u, '0', "case 31 sfixed equal same range ?/=");
    -- case 32: sfixed(3 downto -2)="011010" ?= sfixed(3 downto -2)="011011" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c32_u := c32_a ?= c32_b;
    chku(c32_u, '0', "case 32 sfixed differ in the last bit ?=");
    -- case 33: sfixed(3 downto -2)="011010" ?/= sfixed(3 downto -2)="011011" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c33_u := c33_a ?/= c33_b;
    chku(c33_u, '1', "case 33 sfixed differ in the last bit ?/=");
    -- case 34: sfixed(3 downto -2)="111100" ?= sfixed(0 downto 0)="1" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c34_u := c34_a ?= c34_b;
    chku(c34_u, '1', "case 34 sfixed equal different ranges ?=");
    -- case 35: sfixed(3 downto -2)="111100" ?/= sfixed(0 downto 0)="1" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c35_u := c35_a ?/= c35_b;
    chku(c35_u, '0', "case 35 sfixed equal different ranges ?/=");
    -- case 36: sfixed(3 downto -2)="000100" ?= sfixed(0 downto 0)="0" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c36_u := c36_a ?= c36_b;
    chku(c36_u, '0', "case 36 sfixed different ranges differ ?=");
    -- case 37: sfixed(3 downto -2)="000100" ?/= sfixed(0 downto 0)="0" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c37_u := c37_a ?/= c37_b;
    chku(c37_u, '1', "case 37 sfixed different ranges differ ?/=");
    -- case 38: sfixed(3 downto -2)="01X010" ?= sfixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c38_u := c38_a ?= c38_b;
    chku(c38_u, 'X', "case 38 sfixed X in one operand ?=");
    -- case 39: sfixed(3 downto -2)="01X010" ?/= sfixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c39_u := c39_a ?/= c39_b;
    chku(c39_u, 'X', "case 39 sfixed X in one operand ?/=");
    -- case 40: sfixed(3 downto -2)="0U1010" ?= sfixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c40_u := c40_a ?= c40_b;
    chku(c40_u, 'U', "case 40 sfixed U in one operand ?=");
    -- case 41: sfixed(3 downto -2)="0U1010" ?/= sfixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c41_u := c41_a ?/= c41_b;
    chku(c41_u, 'U', "case 41 sfixed U in one operand ?/=");
    -- case 42: sfixed(3 downto -2)="0Z1010" ?= sfixed(3 downto -2)="0Z1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c42_u := c42_a ?= c42_b;
    chku(c42_u, 'X', "case 42 sfixed Z both sides ?=");
    -- case 43: sfixed(3 downto -2)="0Z1010" ?/= sfixed(3 downto -2)="0Z1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c43_u := c43_a ?/= c43_b;
    chku(c43_u, 'X', "case 43 sfixed Z both sides ?/=");
    -- case 44: sfixed(3 downto -2)="01LH10" ?= sfixed(3 downto -2)="010110" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c44_u := c44_a ?= c44_b;
    chku(c44_u, '1', "case 44 sfixed L H match 0 1 ?=");
    -- case 45: sfixed(3 downto -2)="01LH10" ?/= sfixed(3 downto -2)="010110" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c45_u := c45_a ?/= c45_b;
    chku(c45_u, '0', "case 45 sfixed L H match 0 1 ?/=");
    -- case 46: sfixed(3 downto -2)="0-1010" ?= sfixed(3 downto -2)="011010" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c46_u := c46_a ?= c46_b;
    chku(c46_u, '1', "case 46 sfixed dash matches anything ?=");
    -- case 47: sfixed(3 downto -2)="0-1010" ?/= sfixed(3 downto -2)="011010" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c47_u := c47_a ?/= c47_b;
    chku(c47_u, '0', "case 47 sfixed dash matches anything ?/=");
    -- case 48: sfixed(3 downto -2)="0-1010" ?= sfixed(3 downto -2)="011011" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c48_u := c48_a ?= c48_b;
    chku(c48_u, '0', "case 48 sfixed dash and a differing bit ?=");
    -- case 49: sfixed(3 downto -2)="0-1010" ?/= sfixed(3 downto -2)="011011" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c49_u := c49_a ?/= c49_b;
    chku(c49_u, '1', "case 49 sfixed dash and a differing bit ?/=");
    -- case 50: sfixed(3 downto -2)="0X1010" ?= sfixed(3 downto -2)="011011" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c50_u := c50_a ?= c50_b;
    chku(c50_u, 'X', "case 50 sfixed X above a differing bit gives X ?=");
    -- case 51: sfixed(3 downto -2)="0X1010" ?/= sfixed(3 downto -2)="011011" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c51_u := c51_a ?/= c51_b;
    chku(c51_u, 'X', "case 51 sfixed X above a differing bit gives X ?/=");
    -- case 52: sfixed(3 downto -2)="1X1010" ?= sfixed(3 downto -2)="0X1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c52_u := c52_a ?= c52_b;
    chku(c52_u, 'X', "case 52 sfixed differing bit above X gives X ?=");
    -- case 53: sfixed(3 downto -2)="1X1010" ?/= sfixed(3 downto -2)="0X1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c53_u := c53_a ?/= c53_b;
    chku(c53_u, 'X', "case 53 sfixed differing bit above X gives X ?/=");
    -- case 54: sfixed(3 downto -2)="0U10X0" ?= sfixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c54_u := c54_a ?= c54_b;
    chku(c54_u, 'U', "case 54 sfixed U above X gives U ?=");
    -- case 55: sfixed(3 downto -2)="0U10X0" ?/= sfixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c55_u := c55_a ?/= c55_b;
    chku(c55_u, 'U', "case 55 sfixed U above X gives U ?/=");
    -- case 56: sfixed(3 downto -2)="01101W" ?= sfixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c56_u := c56_a ?= c56_b;
    chku(c56_u, 'X', "case 56 sfixed W in the low bit ?=");
    -- case 57: sfixed(3 downto -2)="01101W" ?/= sfixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c57_u := c57_a ?/= c57_b;
    chku(c57_u, 'X', "case 57 sfixed W in the low bit ?/=");
    -- case 58: sfixed(3 downto 0)="1111" ?= sfixed(7 downto 0)="11111111" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks); sfixed resize sign-extends
    c58_u := c58_a ?= c58_b;
    chku(c58_u, '1', "case 58 sfixed sign extension -1 vs -1 ?=");
    -- case 59: sfixed(3 downto 0)="1111" ?= sfixed(7 downto 0)="00001111" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks); sfixed -1 /= 15
    c59_u := c59_a ?= c59_b;
    chku(c59_u, '0', "case 59 sfixed sign extension -1 vs 15 ?=");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
