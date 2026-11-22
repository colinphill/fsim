-- fsim: top=e2_audit_fixed_misc_8(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: logical operators and or nand nor xor xnor not
-- (vector, mixed std_ulogic and unary reduction forms, body :1267-1786) for ufixed and sfixed. Expected values are derived
-- ufixed with a std_ulogic operand. from the body text and std_logic_1164-body tables cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_8 is
end entity;

architecture audit of e2_audit_fixed_misc_8 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c29_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c29_r : ufixed(3 downto -2);
    variable c29_v : std_ulogic_vector(5 downto 0);
    constant c30_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c30_r : ufixed(3 downto -2);
    variable c30_v : std_ulogic_vector(5 downto 0);
    constant c31_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c31_r : ufixed(3 downto -2);
    variable c31_v : std_ulogic_vector(5 downto 0);
    constant c32_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c32_r : ufixed(3 downto -2);
    variable c32_v : std_ulogic_vector(5 downto 0);
    constant c33_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c33_r : ufixed(3 downto -2);
    variable c33_v : std_ulogic_vector(5 downto 0);
    constant c34_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c34_r : ufixed(3 downto -2);
    variable c34_v : std_ulogic_vector(5 downto 0);
    constant c35_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c35_r : ufixed(3 downto -2);
    variable c35_v : std_ulogic_vector(5 downto 0);
    constant c36_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c36_r : ufixed(3 downto -2);
    variable c36_v : std_ulogic_vector(5 downto 0);
    constant c37_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c37_r : ufixed(3 downto -2);
    variable c37_v : std_ulogic_vector(5 downto 0);
    constant c38_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c38_r : ufixed(3 downto -2);
    variable c38_v : std_ulogic_vector(5 downto 0);
    constant c39_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c39_r : ufixed(3 downto -2);
    variable c39_v : std_ulogic_vector(5 downto 0);
    constant c40_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c40_r : ufixed(3 downto -2);
    variable c40_v : std_ulogic_vector(5 downto 0);
    constant c41_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c41_r : ufixed(3 downto -2);
    variable c41_v : std_ulogic_vector(5 downto 0);
    constant c42_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c42_r : ufixed(3 downto -2);
    variable c42_v : std_ulogic_vector(5 downto 0);
    constant c43_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c43_r : ufixed(3 downto -2);
    variable c43_v : std_ulogic_vector(5 downto 0);
    constant c44_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c44_r : ufixed(3 downto -2);
    variable c44_v : std_ulogic_vector(5 downto 0);
    constant c45_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c45_r : ufixed(3 downto -2);
    variable c45_v : std_ulogic_vector(5 downto 0);
    constant c46_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c46_r : ufixed(3 downto -2);
    variable c46_v : std_ulogic_vector(5 downto 0);
    constant c47_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c47_r : ufixed(3 downto -2);
    variable c47_v : std_ulogic_vector(5 downto 0);
    constant c48_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c48_r : ufixed(3 downto -2);
    variable c48_v : std_ulogic_vector(5 downto 0);
    constant c49_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c49_r : ufixed(3 downto -2);
    variable c49_v : std_ulogic_vector(5 downto 0);
    constant c50_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c50_r : ufixed(3 downto -2);
    variable c50_v : std_ulogic_vector(5 downto 0);
    constant c51_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c51_r : ufixed(3 downto -2);
    variable c51_v : std_ulogic_vector(5 downto 0);
    constant c52_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c52_r : ufixed(3 downto -2);
    variable c52_v : std_ulogic_vector(5 downto 0);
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
    -- case 29: '1' and ufixed "1U0Z-H" = "1U0XX1"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c29_r := '1' and c29_a;
    c29_v(5) := c29_r(3); c29_v(4) := c29_r(2); c29_v(3) := c29_r(1); c29_v(2) := c29_r(0); c29_v(1) := c29_r(-1); c29_v(0) := c29_r(-2);
    chkv(c29_v, "1U0XX1", "case 29 ufixed scalar 1 and");
    -- case 30: ufixed "1U0Z-H" and '1' = "1U0XX1"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c30_r := c30_a and '1';
    c30_v(5) := c30_r(3); c30_v(4) := c30_r(2); c30_v(3) := c30_r(1); c30_v(2) := c30_r(0); c30_v(1) := c30_r(-1); c30_v(0) := c30_r(-2);
    chkv(c30_v, "1U0XX1", "case 30 ufixed and scalar 1");
    -- case 31: 'X' and ufixed "1U0Z-H" = "XU0XXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c31_r := 'X' and c31_a;
    c31_v(5) := c31_r(3); c31_v(4) := c31_r(2); c31_v(3) := c31_r(1); c31_v(2) := c31_r(0); c31_v(1) := c31_r(-1); c31_v(0) := c31_r(-2);
    chkv(c31_v, "XU0XXX", "case 31 ufixed scalar X and");
    -- case 32: ufixed "1U0Z-H" and 'X' = "XU0XXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c32_r := c32_a and 'X';
    c32_v(5) := c32_r(3); c32_v(4) := c32_r(2); c32_v(3) := c32_r(1); c32_v(2) := c32_r(0); c32_v(1) := c32_r(-1); c32_v(0) := c32_r(-2);
    chkv(c32_v, "XU0XXX", "case 32 ufixed and scalar X");
    -- case 33: '1' or ufixed "1U0Z-H" = "111111"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c33_r := '1' or c33_a;
    c33_v(5) := c33_r(3); c33_v(4) := c33_r(2); c33_v(3) := c33_r(1); c33_v(2) := c33_r(0); c33_v(1) := c33_r(-1); c33_v(0) := c33_r(-2);
    chkv(c33_v, "111111", "case 33 ufixed scalar 1 or");
    -- case 34: ufixed "1U0Z-H" or '1' = "111111"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c34_r := c34_a or '1';
    c34_v(5) := c34_r(3); c34_v(4) := c34_r(2); c34_v(3) := c34_r(1); c34_v(2) := c34_r(0); c34_v(1) := c34_r(-1); c34_v(0) := c34_r(-2);
    chkv(c34_v, "111111", "case 34 ufixed or scalar 1");
    -- case 35: 'X' or ufixed "1U0Z-H" = "1UXXX1"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c35_r := 'X' or c35_a;
    c35_v(5) := c35_r(3); c35_v(4) := c35_r(2); c35_v(3) := c35_r(1); c35_v(2) := c35_r(0); c35_v(1) := c35_r(-1); c35_v(0) := c35_r(-2);
    chkv(c35_v, "1UXXX1", "case 35 ufixed scalar X or");
    -- case 36: ufixed "1U0Z-H" or 'X' = "1UXXX1"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c36_r := c36_a or 'X';
    c36_v(5) := c36_r(3); c36_v(4) := c36_r(2); c36_v(3) := c36_r(1); c36_v(2) := c36_r(0); c36_v(1) := c36_r(-1); c36_v(0) := c36_r(-2);
    chkv(c36_v, "1UXXX1", "case 36 ufixed or scalar X");
    -- case 37: '1' xor ufixed "1U0Z-H" = "0U1XX0"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c37_r := '1' xor c37_a;
    c37_v(5) := c37_r(3); c37_v(4) := c37_r(2); c37_v(3) := c37_r(1); c37_v(2) := c37_r(0); c37_v(1) := c37_r(-1); c37_v(0) := c37_r(-2);
    chkv(c37_v, "0U1XX0", "case 37 ufixed scalar 1 xor");
    -- case 38: ufixed "1U0Z-H" xor '1' = "0U1XX0"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c38_r := c38_a xor '1';
    c38_v(5) := c38_r(3); c38_v(4) := c38_r(2); c38_v(3) := c38_r(1); c38_v(2) := c38_r(0); c38_v(1) := c38_r(-1); c38_v(0) := c38_r(-2);
    chkv(c38_v, "0U1XX0", "case 38 ufixed xor scalar 1");
    -- case 39: 'X' xor ufixed "1U0Z-H" = "XUXXXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c39_r := 'X' xor c39_a;
    c39_v(5) := c39_r(3); c39_v(4) := c39_r(2); c39_v(3) := c39_r(1); c39_v(2) := c39_r(0); c39_v(1) := c39_r(-1); c39_v(0) := c39_r(-2);
    chkv(c39_v, "XUXXXX", "case 39 ufixed scalar X xor");
    -- case 40: ufixed "1U0Z-H" xor 'X' = "XUXXXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c40_r := c40_a xor 'X';
    c40_v(5) := c40_r(3); c40_v(4) := c40_r(2); c40_v(3) := c40_r(1); c40_v(2) := c40_r(0); c40_v(1) := c40_r(-1); c40_v(0) := c40_r(-2);
    chkv(c40_v, "XUXXXX", "case 40 ufixed xor scalar X");
    -- case 41: '1' nand ufixed "1U0Z-H" = "0U1XX0"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c41_r := '1' nand c41_a;
    c41_v(5) := c41_r(3); c41_v(4) := c41_r(2); c41_v(3) := c41_r(1); c41_v(2) := c41_r(0); c41_v(1) := c41_r(-1); c41_v(0) := c41_r(-2);
    chkv(c41_v, "0U1XX0", "case 41 ufixed scalar 1 nand");
    -- case 42: ufixed "1U0Z-H" nand '1' = "0U1XX0"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c42_r := c42_a nand '1';
    c42_v(5) := c42_r(3); c42_v(4) := c42_r(2); c42_v(3) := c42_r(1); c42_v(2) := c42_r(0); c42_v(1) := c42_r(-1); c42_v(0) := c42_r(-2);
    chkv(c42_v, "0U1XX0", "case 42 ufixed nand scalar 1");
    -- case 43: 'X' nand ufixed "1U0Z-H" = "XU1XXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c43_r := 'X' nand c43_a;
    c43_v(5) := c43_r(3); c43_v(4) := c43_r(2); c43_v(3) := c43_r(1); c43_v(2) := c43_r(0); c43_v(1) := c43_r(-1); c43_v(0) := c43_r(-2);
    chkv(c43_v, "XU1XXX", "case 43 ufixed scalar X nand");
    -- case 44: ufixed "1U0Z-H" nand 'X' = "XU1XXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c44_r := c44_a nand 'X';
    c44_v(5) := c44_r(3); c44_v(4) := c44_r(2); c44_v(3) := c44_r(1); c44_v(2) := c44_r(0); c44_v(1) := c44_r(-1); c44_v(0) := c44_r(-2);
    chkv(c44_v, "XU1XXX", "case 44 ufixed nand scalar X");
    -- case 45: '1' nor ufixed "1U0Z-H" = "000000"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c45_r := '1' nor c45_a;
    c45_v(5) := c45_r(3); c45_v(4) := c45_r(2); c45_v(3) := c45_r(1); c45_v(2) := c45_r(0); c45_v(1) := c45_r(-1); c45_v(0) := c45_r(-2);
    chkv(c45_v, "000000", "case 45 ufixed scalar 1 nor");
    -- case 46: ufixed "1U0Z-H" nor '1' = "000000"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c46_r := c46_a nor '1';
    c46_v(5) := c46_r(3); c46_v(4) := c46_r(2); c46_v(3) := c46_r(1); c46_v(2) := c46_r(0); c46_v(1) := c46_r(-1); c46_v(0) := c46_r(-2);
    chkv(c46_v, "000000", "case 46 ufixed nor scalar 1");
    -- case 47: 'X' nor ufixed "1U0Z-H" = "0UXXX0"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c47_r := 'X' nor c47_a;
    c47_v(5) := c47_r(3); c47_v(4) := c47_r(2); c47_v(3) := c47_r(1); c47_v(2) := c47_r(0); c47_v(1) := c47_r(-1); c47_v(0) := c47_r(-2);
    chkv(c47_v, "0UXXX0", "case 47 ufixed scalar X nor");
    -- case 48: ufixed "1U0Z-H" nor 'X' = "0UXXX0"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c48_r := c48_a nor 'X';
    c48_v(5) := c48_r(3); c48_v(4) := c48_r(2); c48_v(3) := c48_r(1); c48_v(2) := c48_r(0); c48_v(1) := c48_r(-1); c48_v(0) := c48_r(-2);
    chkv(c48_v, "0UXXX0", "case 48 ufixed nor scalar X");
    -- case 49: '1' xnor ufixed "1U0Z-H" = "1U0XX1"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c49_r := '1' xnor c49_a;
    c49_v(5) := c49_r(3); c49_v(4) := c49_r(2); c49_v(3) := c49_r(1); c49_v(2) := c49_r(0); c49_v(1) := c49_r(-1); c49_v(0) := c49_r(-2);
    chkv(c49_v, "1U0XX1", "case 49 ufixed scalar 1 xnor");
    -- case 50: ufixed "1U0Z-H" xnor '1' = "1U0XX1"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c50_r := c50_a xnor '1';
    c50_v(5) := c50_r(3); c50_v(4) := c50_r(2); c50_v(3) := c50_r(1); c50_v(2) := c50_r(0); c50_v(1) := c50_r(-1); c50_v(0) := c50_r(-2);
    chkv(c50_v, "1U0XX1", "case 50 ufixed xnor scalar 1");
    -- case 51: 'X' xnor ufixed "1U0Z-H" = "XUXXXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c51_r := 'X' xnor c51_a;
    c51_v(5) := c51_r(3); c51_v(4) := c51_r(2); c51_v(3) := c51_r(1); c51_v(2) := c51_r(0); c51_v(1) := c51_r(-1); c51_v(0) := c51_r(-2);
    chkv(c51_v, "XUXXXX", "case 51 ufixed scalar X xnor");
    -- case 52: ufixed "1U0Z-H" xnor 'X' = "XUXXXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c52_r := c52_a xnor 'X';
    c52_v(5) := c52_r(3); c52_v(4) := c52_r(2); c52_v(3) := c52_r(1); c52_v(2) := c52_r(0); c52_v(1) := c52_r(-1); c52_v(0) := c52_r(-2);
    chkv(c52_v, "XUXXXX", "case 52 ufixed xnor scalar X");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
