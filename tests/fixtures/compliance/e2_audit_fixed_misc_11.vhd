-- fsim: top=e2_audit_fixed_misc_11(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: logical operators and or nand nor xor xnor not
-- (vector, mixed std_ulogic and unary reduction forms, body :1267-1786) for ufixed and sfixed. Expected values are derived
-- sfixed with a std_ulogic operand. from the body text and std_logic_1164-body tables cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_11 is
end entity;

architecture audit of e2_audit_fixed_misc_11 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c105_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c105_r : sfixed(3 downto -2);
    variable c105_v : std_ulogic_vector(5 downto 0);
    constant c106_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c106_r : sfixed(3 downto -2);
    variable c106_v : std_ulogic_vector(5 downto 0);
    constant c107_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c107_r : sfixed(3 downto -2);
    variable c107_v : std_ulogic_vector(5 downto 0);
    constant c108_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c108_r : sfixed(3 downto -2);
    variable c108_v : std_ulogic_vector(5 downto 0);
    constant c109_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c109_r : sfixed(3 downto -2);
    variable c109_v : std_ulogic_vector(5 downto 0);
    constant c110_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c110_r : sfixed(3 downto -2);
    variable c110_v : std_ulogic_vector(5 downto 0);
    constant c111_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c111_r : sfixed(3 downto -2);
    variable c111_v : std_ulogic_vector(5 downto 0);
    constant c112_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c112_r : sfixed(3 downto -2);
    variable c112_v : std_ulogic_vector(5 downto 0);
    constant c113_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c113_r : sfixed(3 downto -2);
    variable c113_v : std_ulogic_vector(5 downto 0);
    constant c114_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c114_r : sfixed(3 downto -2);
    variable c114_v : std_ulogic_vector(5 downto 0);
    constant c115_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c115_r : sfixed(3 downto -2);
    variable c115_v : std_ulogic_vector(5 downto 0);
    constant c116_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c116_r : sfixed(3 downto -2);
    variable c116_v : std_ulogic_vector(5 downto 0);
    constant c117_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c117_r : sfixed(3 downto -2);
    variable c117_v : std_ulogic_vector(5 downto 0);
    constant c118_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c118_r : sfixed(3 downto -2);
    variable c118_v : std_ulogic_vector(5 downto 0);
    constant c119_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c119_r : sfixed(3 downto -2);
    variable c119_v : std_ulogic_vector(5 downto 0);
    constant c120_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c120_r : sfixed(3 downto -2);
    variable c120_v : std_ulogic_vector(5 downto 0);
    constant c121_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c121_r : sfixed(3 downto -2);
    variable c121_v : std_ulogic_vector(5 downto 0);
    constant c122_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c122_r : sfixed(3 downto -2);
    variable c122_v : std_ulogic_vector(5 downto 0);
    constant c123_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c123_r : sfixed(3 downto -2);
    variable c123_v : std_ulogic_vector(5 downto 0);
    constant c124_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c124_r : sfixed(3 downto -2);
    variable c124_v : std_ulogic_vector(5 downto 0);
    constant c125_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c125_r : sfixed(3 downto -2);
    variable c125_v : std_ulogic_vector(5 downto 0);
    constant c126_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c126_r : sfixed(3 downto -2);
    variable c126_v : std_ulogic_vector(5 downto 0);
    constant c127_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c127_r : sfixed(3 downto -2);
    variable c127_v : std_ulogic_vector(5 downto 0);
    constant c128_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c128_r : sfixed(3 downto -2);
    variable c128_v : std_ulogic_vector(5 downto 0);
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
    -- case 105: '1' and sfixed "1U0Z-H" = "1U0XX1"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c105_r := '1' and c105_a;
    c105_v(5) := c105_r(3); c105_v(4) := c105_r(2); c105_v(3) := c105_r(1); c105_v(2) := c105_r(0); c105_v(1) := c105_r(-1); c105_v(0) := c105_r(-2);
    chkv(c105_v, "1U0XX1", "case 105 sfixed scalar 1 and");
    -- case 106: sfixed "1U0Z-H" and '1' = "1U0XX1"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c106_r := c106_a and '1';
    c106_v(5) := c106_r(3); c106_v(4) := c106_r(2); c106_v(3) := c106_r(1); c106_v(2) := c106_r(0); c106_v(1) := c106_r(-1); c106_v(0) := c106_r(-2);
    chkv(c106_v, "1U0XX1", "case 106 sfixed and scalar 1");
    -- case 107: 'X' and sfixed "1U0Z-H" = "XU0XXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c107_r := 'X' and c107_a;
    c107_v(5) := c107_r(3); c107_v(4) := c107_r(2); c107_v(3) := c107_r(1); c107_v(2) := c107_r(0); c107_v(1) := c107_r(-1); c107_v(0) := c107_r(-2);
    chkv(c107_v, "XU0XXX", "case 107 sfixed scalar X and");
    -- case 108: sfixed "1U0Z-H" and 'X' = "XU0XXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c108_r := c108_a and 'X';
    c108_v(5) := c108_r(3); c108_v(4) := c108_r(2); c108_v(3) := c108_r(1); c108_v(2) := c108_r(0); c108_v(1) := c108_r(-1); c108_v(0) := c108_r(-2);
    chkv(c108_v, "XU0XXX", "case 108 sfixed and scalar X");
    -- case 109: '1' or sfixed "1U0Z-H" = "111111"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c109_r := '1' or c109_a;
    c109_v(5) := c109_r(3); c109_v(4) := c109_r(2); c109_v(3) := c109_r(1); c109_v(2) := c109_r(0); c109_v(1) := c109_r(-1); c109_v(0) := c109_r(-2);
    chkv(c109_v, "111111", "case 109 sfixed scalar 1 or");
    -- case 110: sfixed "1U0Z-H" or '1' = "111111"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c110_r := c110_a or '1';
    c110_v(5) := c110_r(3); c110_v(4) := c110_r(2); c110_v(3) := c110_r(1); c110_v(2) := c110_r(0); c110_v(1) := c110_r(-1); c110_v(0) := c110_r(-2);
    chkv(c110_v, "111111", "case 110 sfixed or scalar 1");
    -- case 111: 'X' or sfixed "1U0Z-H" = "1UXXX1"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c111_r := 'X' or c111_a;
    c111_v(5) := c111_r(3); c111_v(4) := c111_r(2); c111_v(3) := c111_r(1); c111_v(2) := c111_r(0); c111_v(1) := c111_r(-1); c111_v(0) := c111_r(-2);
    chkv(c111_v, "1UXXX1", "case 111 sfixed scalar X or");
    -- case 112: sfixed "1U0Z-H" or 'X' = "1UXXX1"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c112_r := c112_a or 'X';
    c112_v(5) := c112_r(3); c112_v(4) := c112_r(2); c112_v(3) := c112_r(1); c112_v(2) := c112_r(0); c112_v(1) := c112_r(-1); c112_v(0) := c112_r(-2);
    chkv(c112_v, "1UXXX1", "case 112 sfixed or scalar X");
    -- case 113: '1' xor sfixed "1U0Z-H" = "0U1XX0"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c113_r := '1' xor c113_a;
    c113_v(5) := c113_r(3); c113_v(4) := c113_r(2); c113_v(3) := c113_r(1); c113_v(2) := c113_r(0); c113_v(1) := c113_r(-1); c113_v(0) := c113_r(-2);
    chkv(c113_v, "0U1XX0", "case 113 sfixed scalar 1 xor");
    -- case 114: sfixed "1U0Z-H" xor '1' = "0U1XX0"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c114_r := c114_a xor '1';
    c114_v(5) := c114_r(3); c114_v(4) := c114_r(2); c114_v(3) := c114_r(1); c114_v(2) := c114_r(0); c114_v(1) := c114_r(-1); c114_v(0) := c114_r(-2);
    chkv(c114_v, "0U1XX0", "case 114 sfixed xor scalar 1");
    -- case 115: 'X' xor sfixed "1U0Z-H" = "XUXXXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c115_r := 'X' xor c115_a;
    c115_v(5) := c115_r(3); c115_v(4) := c115_r(2); c115_v(3) := c115_r(1); c115_v(2) := c115_r(0); c115_v(1) := c115_r(-1); c115_v(0) := c115_r(-2);
    chkv(c115_v, "XUXXXX", "case 115 sfixed scalar X xor");
    -- case 116: sfixed "1U0Z-H" xor 'X' = "XUXXXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c116_r := c116_a xor 'X';
    c116_v(5) := c116_r(3); c116_v(4) := c116_r(2); c116_v(3) := c116_r(1); c116_v(2) := c116_r(0); c116_v(1) := c116_r(-1); c116_v(0) := c116_r(-2);
    chkv(c116_v, "XUXXXX", "case 116 sfixed xor scalar X");
    -- case 117: '1' nand sfixed "1U0Z-H" = "0U1XX0"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c117_r := '1' nand c117_a;
    c117_v(5) := c117_r(3); c117_v(4) := c117_r(2); c117_v(3) := c117_r(1); c117_v(2) := c117_r(0); c117_v(1) := c117_r(-1); c117_v(0) := c117_r(-2);
    chkv(c117_v, "0U1XX0", "case 117 sfixed scalar 1 nand");
    -- case 118: sfixed "1U0Z-H" nand '1' = "0U1XX0"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c118_r := c118_a nand '1';
    c118_v(5) := c118_r(3); c118_v(4) := c118_r(2); c118_v(3) := c118_r(1); c118_v(2) := c118_r(0); c118_v(1) := c118_r(-1); c118_v(0) := c118_r(-2);
    chkv(c118_v, "0U1XX0", "case 118 sfixed nand scalar 1");
    -- case 119: 'X' nand sfixed "1U0Z-H" = "XU1XXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c119_r := 'X' nand c119_a;
    c119_v(5) := c119_r(3); c119_v(4) := c119_r(2); c119_v(3) := c119_r(1); c119_v(2) := c119_r(0); c119_v(1) := c119_r(-1); c119_v(0) := c119_r(-2);
    chkv(c119_v, "XU1XXX", "case 119 sfixed scalar X nand");
    -- case 120: sfixed "1U0Z-H" nand 'X' = "XU1XXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c120_r := c120_a nand 'X';
    c120_v(5) := c120_r(3); c120_v(4) := c120_r(2); c120_v(3) := c120_r(1); c120_v(2) := c120_r(0); c120_v(1) := c120_r(-1); c120_v(0) := c120_r(-2);
    chkv(c120_v, "XU1XXX", "case 120 sfixed nand scalar X");
    -- case 121: '1' nor sfixed "1U0Z-H" = "000000"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c121_r := '1' nor c121_a;
    c121_v(5) := c121_r(3); c121_v(4) := c121_r(2); c121_v(3) := c121_r(1); c121_v(2) := c121_r(0); c121_v(1) := c121_r(-1); c121_v(0) := c121_r(-2);
    chkv(c121_v, "000000", "case 121 sfixed scalar 1 nor");
    -- case 122: sfixed "1U0Z-H" nor '1' = "000000"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c122_r := c122_a nor '1';
    c122_v(5) := c122_r(3); c122_v(4) := c122_r(2); c122_v(3) := c122_r(1); c122_v(2) := c122_r(0); c122_v(1) := c122_r(-1); c122_v(0) := c122_r(-2);
    chkv(c122_v, "000000", "case 122 sfixed nor scalar 1");
    -- case 123: 'X' nor sfixed "1U0Z-H" = "0UXXX0"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c123_r := 'X' nor c123_a;
    c123_v(5) := c123_r(3); c123_v(4) := c123_r(2); c123_v(3) := c123_r(1); c123_v(2) := c123_r(0); c123_v(1) := c123_r(-1); c123_v(0) := c123_r(-2);
    chkv(c123_v, "0UXXX0", "case 123 sfixed scalar X nor");
    -- case 124: sfixed "1U0Z-H" nor 'X' = "0UXXX0"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c124_r := c124_a nor 'X';
    c124_v(5) := c124_r(3); c124_v(4) := c124_r(2); c124_v(3) := c124_r(1); c124_v(2) := c124_r(0); c124_v(1) := c124_r(-1); c124_v(0) := c124_r(-2);
    chkv(c124_v, "0UXXX0", "case 124 sfixed nor scalar X");
    -- case 125: '1' xnor sfixed "1U0Z-H" = "1U0XX1"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c125_r := '1' xnor c125_a;
    c125_v(5) := c125_r(3); c125_v(4) := c125_r(2); c125_v(3) := c125_r(1); c125_v(2) := c125_r(0); c125_v(1) := c125_r(-1); c125_v(0) := c125_r(-2);
    chkv(c125_v, "1U0XX1", "case 125 sfixed scalar 1 xnor");
    -- case 126: sfixed "1U0Z-H" xnor '1' = "1U0XX1"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c126_r := c126_a xnor '1';
    c126_v(5) := c126_r(3); c126_v(4) := c126_r(2); c126_v(3) := c126_r(1); c126_v(2) := c126_r(0); c126_v(1) := c126_r(-1); c126_v(0) := c126_r(-2);
    chkv(c126_v, "1U0XX1", "case 126 sfixed xnor scalar 1");
    -- case 127: 'X' xnor sfixed "1U0Z-H" = "XUXXXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c127_r := 'X' xnor c127_a;
    c127_v(5) := c127_r(3); c127_v(4) := c127_r(2); c127_v(3) := c127_r(1); c127_v(2) := c127_r(0); c127_v(1) := c127_r(-1); c127_v(0) := c127_r(-2);
    chkv(c127_v, "XUXXXX", "case 127 sfixed scalar X xnor");
    -- case 128: sfixed "1U0Z-H" xnor 'X' = "XUXXXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c128_r := c128_a xnor 'X';
    c128_v(5) := c128_r(3); c128_v(4) := c128_r(2); c128_v(3) := c128_r(1); c128_v(2) := c128_r(0); c128_v(1) := c128_r(-1); c128_v(0) := c128_r(-2);
    chkv(c128_v, "XUXXXX", "case 128 sfixed xnor scalar X");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
