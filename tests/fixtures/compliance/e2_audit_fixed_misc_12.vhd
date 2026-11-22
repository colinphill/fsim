-- fsim: top=e2_audit_fixed_misc_12(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: logical operators and or nand nor xor xnor not
-- (vector, mixed std_ulogic and unary reduction forms, body :1267-1786) for ufixed and sfixed. Expected values are derived
-- sfixed unary reductions. from the body text and std_logic_1164-body tables cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_12 is
end entity;

architecture audit of e2_audit_fixed_misc_12 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c129_a : sfixed(3 downto -2) := "111111";
    variable c129_u : std_ulogic;
    constant c130_a : sfixed(3 downto -2) := "011010";
    variable c130_u : std_ulogic;
    constant c131_a : sfixed(3 downto -2) := "000000";
    variable c131_u : std_ulogic;
    constant c132_a : sfixed(3 downto -2) := "1UX0Z1";
    variable c132_u : std_ulogic;
    constant c133_a : sfixed(3 downto -2) := "111111";
    variable c133_u : std_ulogic;
    constant c134_a : sfixed(3 downto -2) := "011010";
    variable c134_u : std_ulogic;
    constant c135_a : sfixed(3 downto -2) := "000000";
    variable c135_u : std_ulogic;
    constant c136_a : sfixed(3 downto -2) := "1UX0Z1";
    variable c136_u : std_ulogic;
    constant c137_a : sfixed(3 downto -2) := "111111";
    variable c137_u : std_ulogic;
    constant c138_a : sfixed(3 downto -2) := "011010";
    variable c138_u : std_ulogic;
    constant c139_a : sfixed(3 downto -2) := "000000";
    variable c139_u : std_ulogic;
    constant c140_a : sfixed(3 downto -2) := "1UX0Z1";
    variable c140_u : std_ulogic;
    constant c141_a : sfixed(3 downto -2) := "111111";
    variable c141_u : std_ulogic;
    constant c142_a : sfixed(3 downto -2) := "011010";
    variable c142_u : std_ulogic;
    constant c143_a : sfixed(3 downto -2) := "000000";
    variable c143_u : std_ulogic;
    constant c144_a : sfixed(3 downto -2) := "1UX0Z1";
    variable c144_u : std_ulogic;
    constant c145_a : sfixed(3 downto -2) := "111111";
    variable c145_u : std_ulogic;
    constant c146_a : sfixed(3 downto -2) := "011010";
    variable c146_u : std_ulogic;
    constant c147_a : sfixed(3 downto -2) := "000000";
    variable c147_u : std_ulogic;
    constant c148_a : sfixed(3 downto -2) := "1UX0Z1";
    variable c148_u : std_ulogic;
    constant c149_a : sfixed(3 downto -2) := "111111";
    variable c149_u : std_ulogic;
    constant c150_a : sfixed(3 downto -2) := "011010";
    variable c150_u : std_ulogic;
    constant c151_a : sfixed(3 downto -2) := "000000";
    variable c151_u : std_ulogic;
    constant c152_a : sfixed(3 downto -2) := "1UX0Z1";
    variable c152_u : std_ulogic;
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
    -- case 129: unary and sfixed "111111" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c129_u := and c129_a;
    chku(c129_u, '1', "case 129 sfixed reduction and 111111");
    -- case 130: unary and sfixed "011010" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c130_u := and c130_a;
    chku(c130_u, '0', "case 130 sfixed reduction and 011010");
    -- case 131: unary and sfixed "000000" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c131_u := and c131_a;
    chku(c131_u, '0', "case 131 sfixed reduction and 000000");
    -- case 132: unary and sfixed "1UX0Z1" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c132_u := and c132_a;
    chku(c132_u, '0', "case 132 sfixed reduction and 1UX0Z1");
    -- case 133: unary or sfixed "111111" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c133_u := or c133_a;
    chku(c133_u, '1', "case 133 sfixed reduction or 111111");
    -- case 134: unary or sfixed "011010" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c134_u := or c134_a;
    chku(c134_u, '1', "case 134 sfixed reduction or 011010");
    -- case 135: unary or sfixed "000000" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c135_u := or c135_a;
    chku(c135_u, '0', "case 135 sfixed reduction or 000000");
    -- case 136: unary or sfixed "1UX0Z1" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c136_u := or c136_a;
    chku(c136_u, '1', "case 136 sfixed reduction or 1UX0Z1");
    -- case 137: unary nand sfixed "111111" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c137_u := nand c137_a;
    chku(c137_u, '0', "case 137 sfixed reduction nand 111111");
    -- case 138: unary nand sfixed "011010" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c138_u := nand c138_a;
    chku(c138_u, '1', "case 138 sfixed reduction nand 011010");
    -- case 139: unary nand sfixed "000000" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c139_u := nand c139_a;
    chku(c139_u, '1', "case 139 sfixed reduction nand 000000");
    -- case 140: unary nand sfixed "1UX0Z1" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c140_u := nand c140_a;
    chku(c140_u, '1', "case 140 sfixed reduction nand 1UX0Z1");
    -- case 141: unary nor sfixed "111111" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c141_u := nor c141_a;
    chku(c141_u, '0', "case 141 sfixed reduction nor 111111");
    -- case 142: unary nor sfixed "011010" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c142_u := nor c142_a;
    chku(c142_u, '0', "case 142 sfixed reduction nor 011010");
    -- case 143: unary nor sfixed "000000" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c143_u := nor c143_a;
    chku(c143_u, '1', "case 143 sfixed reduction nor 000000");
    -- case 144: unary nor sfixed "1UX0Z1" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c144_u := nor c144_a;
    chku(c144_u, '0', "case 144 sfixed reduction nor 1UX0Z1");
    -- case 145: unary xor sfixed "111111" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c145_u := xor c145_a;
    chku(c145_u, '0', "case 145 sfixed reduction xor 111111");
    -- case 146: unary xor sfixed "011010" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c146_u := xor c146_a;
    chku(c146_u, '1', "case 146 sfixed reduction xor 011010");
    -- case 147: unary xor sfixed "000000" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c147_u := xor c147_a;
    chku(c147_u, '0', "case 147 sfixed reduction xor 000000");
    -- case 148: unary xor sfixed "1UX0Z1" = 'U'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c148_u := xor c148_a;
    chku(c148_u, 'U', "case 148 sfixed reduction xor 1UX0Z1");
    -- case 149: unary xnor sfixed "111111" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c149_u := xnor c149_a;
    chku(c149_u, '1', "case 149 sfixed reduction xnor 111111");
    -- case 150: unary xnor sfixed "011010" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c150_u := xnor c150_a;
    chku(c150_u, '0', "case 150 sfixed reduction xnor 011010");
    -- case 151: unary xnor sfixed "000000" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c151_u := xnor c151_a;
    chku(c151_u, '1', "case 151 sfixed reduction xnor 000000");
    -- case 152: unary xnor sfixed "1UX0Z1" = 'U'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c152_u := xnor c152_a;
    chku(c152_u, 'U', "case 152 sfixed reduction xnor 1UX0Z1");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
