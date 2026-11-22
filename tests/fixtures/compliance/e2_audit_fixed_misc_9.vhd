-- fsim: top=e2_audit_fixed_misc_9(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: logical operators and or nand nor xor xnor not
-- (vector, mixed std_ulogic and unary reduction forms, body :1267-1786) for ufixed and sfixed. Expected values are derived
-- ufixed unary reductions. from the body text and std_logic_1164-body tables cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_9 is
end entity;

architecture audit of e2_audit_fixed_misc_9 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c53_a : ufixed(3 downto -2) := "111111";
    variable c53_u : std_ulogic;
    constant c54_a : ufixed(3 downto -2) := "011010";
    variable c54_u : std_ulogic;
    constant c55_a : ufixed(3 downto -2) := "000000";
    variable c55_u : std_ulogic;
    constant c56_a : ufixed(3 downto -2) := "1UX0Z1";
    variable c56_u : std_ulogic;
    constant c57_a : ufixed(3 downto -2) := "111111";
    variable c57_u : std_ulogic;
    constant c58_a : ufixed(3 downto -2) := "011010";
    variable c58_u : std_ulogic;
    constant c59_a : ufixed(3 downto -2) := "000000";
    variable c59_u : std_ulogic;
    constant c60_a : ufixed(3 downto -2) := "1UX0Z1";
    variable c60_u : std_ulogic;
    constant c61_a : ufixed(3 downto -2) := "111111";
    variable c61_u : std_ulogic;
    constant c62_a : ufixed(3 downto -2) := "011010";
    variable c62_u : std_ulogic;
    constant c63_a : ufixed(3 downto -2) := "000000";
    variable c63_u : std_ulogic;
    constant c64_a : ufixed(3 downto -2) := "1UX0Z1";
    variable c64_u : std_ulogic;
    constant c65_a : ufixed(3 downto -2) := "111111";
    variable c65_u : std_ulogic;
    constant c66_a : ufixed(3 downto -2) := "011010";
    variable c66_u : std_ulogic;
    constant c67_a : ufixed(3 downto -2) := "000000";
    variable c67_u : std_ulogic;
    constant c68_a : ufixed(3 downto -2) := "1UX0Z1";
    variable c68_u : std_ulogic;
    constant c69_a : ufixed(3 downto -2) := "111111";
    variable c69_u : std_ulogic;
    constant c70_a : ufixed(3 downto -2) := "011010";
    variable c70_u : std_ulogic;
    constant c71_a : ufixed(3 downto -2) := "000000";
    variable c71_u : std_ulogic;
    constant c72_a : ufixed(3 downto -2) := "1UX0Z1";
    variable c72_u : std_ulogic;
    constant c73_a : ufixed(3 downto -2) := "111111";
    variable c73_u : std_ulogic;
    constant c74_a : ufixed(3 downto -2) := "011010";
    variable c74_u : std_ulogic;
    constant c75_a : ufixed(3 downto -2) := "000000";
    variable c75_u : std_ulogic;
    constant c76_a : ufixed(3 downto -2) := "1UX0Z1";
    variable c76_u : std_ulogic;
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
    -- case 53: unary and ufixed "111111" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c53_u := and c53_a;
    chku(c53_u, '1', "case 53 ufixed reduction and 111111");
    -- case 54: unary and ufixed "011010" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c54_u := and c54_a;
    chku(c54_u, '0', "case 54 ufixed reduction and 011010");
    -- case 55: unary and ufixed "000000" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c55_u := and c55_a;
    chku(c55_u, '0', "case 55 ufixed reduction and 000000");
    -- case 56: unary and ufixed "1UX0Z1" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c56_u := and c56_a;
    chku(c56_u, '0', "case 56 ufixed reduction and 1UX0Z1");
    -- case 57: unary or ufixed "111111" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c57_u := or c57_a;
    chku(c57_u, '1', "case 57 ufixed reduction or 111111");
    -- case 58: unary or ufixed "011010" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c58_u := or c58_a;
    chku(c58_u, '1', "case 58 ufixed reduction or 011010");
    -- case 59: unary or ufixed "000000" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c59_u := or c59_a;
    chku(c59_u, '0', "case 59 ufixed reduction or 000000");
    -- case 60: unary or ufixed "1UX0Z1" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c60_u := or c60_a;
    chku(c60_u, '1', "case 60 ufixed reduction or 1UX0Z1");
    -- case 61: unary nand ufixed "111111" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c61_u := nand c61_a;
    chku(c61_u, '0', "case 61 ufixed reduction nand 111111");
    -- case 62: unary nand ufixed "011010" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c62_u := nand c62_a;
    chku(c62_u, '1', "case 62 ufixed reduction nand 011010");
    -- case 63: unary nand ufixed "000000" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c63_u := nand c63_a;
    chku(c63_u, '1', "case 63 ufixed reduction nand 000000");
    -- case 64: unary nand ufixed "1UX0Z1" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c64_u := nand c64_a;
    chku(c64_u, '1', "case 64 ufixed reduction nand 1UX0Z1");
    -- case 65: unary nor ufixed "111111" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c65_u := nor c65_a;
    chku(c65_u, '0', "case 65 ufixed reduction nor 111111");
    -- case 66: unary nor ufixed "011010" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c66_u := nor c66_a;
    chku(c66_u, '0', "case 66 ufixed reduction nor 011010");
    -- case 67: unary nor ufixed "000000" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c67_u := nor c67_a;
    chku(c67_u, '1', "case 67 ufixed reduction nor 000000");
    -- case 68: unary nor ufixed "1UX0Z1" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c68_u := nor c68_a;
    chku(c68_u, '0', "case 68 ufixed reduction nor 1UX0Z1");
    -- case 69: unary xor ufixed "111111" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c69_u := xor c69_a;
    chku(c69_u, '0', "case 69 ufixed reduction xor 111111");
    -- case 70: unary xor ufixed "011010" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c70_u := xor c70_a;
    chku(c70_u, '1', "case 70 ufixed reduction xor 011010");
    -- case 71: unary xor ufixed "000000" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c71_u := xor c71_a;
    chku(c71_u, '0', "case 71 ufixed reduction xor 000000");
    -- case 72: unary xor ufixed "1UX0Z1" = 'U'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c72_u := xor c72_a;
    chku(c72_u, 'U', "case 72 ufixed reduction xor 1UX0Z1");
    -- case 73: unary xnor ufixed "111111" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c73_u := xnor c73_a;
    chku(c73_u, '1', "case 73 ufixed reduction xnor 111111");
    -- case 74: unary xnor ufixed "011010" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c74_u := xnor c74_a;
    chku(c74_u, '0', "case 74 ufixed reduction xnor 011010");
    -- case 75: unary xnor ufixed "000000" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c75_u := xnor c75_a;
    chku(c75_u, '1', "case 75 ufixed reduction xnor 000000");
    -- case 76: unary xnor ufixed "1UX0Z1" = 'U'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c76_u := xnor c76_a;
    chku(c76_u, 'U', "case 76 ufixed reduction xnor 1UX0Z1");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
