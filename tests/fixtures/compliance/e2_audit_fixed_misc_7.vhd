-- fsim: top=e2_audit_fixed_misc_7(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: logical operators and or nand nor xor xnor not
-- (vector, mixed std_ulogic and unary reduction forms, body :1267-1786) for ufixed and sfixed. Expected values are derived
-- ufixed vector forms. from the body text and std_logic_1164-body tables cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_7 is
end entity;

architecture audit of e2_audit_fixed_misc_7 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c1_a : ufixed(3 downto -2) := "011010";
    constant c1_b : ufixed(3 downto -2) := "110011";
    variable c1_r : ufixed(3 downto -2);
    variable c1_v : std_ulogic_vector(5 downto 0);
    constant c2_a : ufixed(3 downto -2) := "1UX0Z1";
    constant c2_b : ufixed(3 downto -2) := "0101HL";
    variable c2_r : ufixed(3 downto -2);
    variable c2_v : std_ulogic_vector(5 downto 0);
    constant c3_a : ufixed(3 downto -2) := "-10WLH";
    constant c3_b : ufixed(3 downto -2) := "H1-0XZ";
    variable c3_r : ufixed(3 downto -2);
    variable c3_v : std_ulogic_vector(5 downto 0);
    constant c4_a : ufixed(3 downto -2) := "ZZZZZZ";
    constant c4_b : ufixed(3 downto -2) := "UUUUUU";
    variable c4_r : ufixed(3 downto -2);
    variable c4_v : std_ulogic_vector(5 downto 0);
    constant c5_a : ufixed(3 downto -2) := "011010";
    constant c5_b : ufixed(3 downto -2) := "110011";
    variable c5_r : ufixed(3 downto -2);
    variable c5_v : std_ulogic_vector(5 downto 0);
    constant c6_a : ufixed(3 downto -2) := "1UX0Z1";
    constant c6_b : ufixed(3 downto -2) := "0101HL";
    variable c6_r : ufixed(3 downto -2);
    variable c6_v : std_ulogic_vector(5 downto 0);
    constant c7_a : ufixed(3 downto -2) := "-10WLH";
    constant c7_b : ufixed(3 downto -2) := "H1-0XZ";
    variable c7_r : ufixed(3 downto -2);
    variable c7_v : std_ulogic_vector(5 downto 0);
    constant c8_a : ufixed(3 downto -2) := "ZZZZZZ";
    constant c8_b : ufixed(3 downto -2) := "UUUUUU";
    variable c8_r : ufixed(3 downto -2);
    variable c8_v : std_ulogic_vector(5 downto 0);
    constant c9_a : ufixed(3 downto -2) := "011010";
    constant c9_b : ufixed(3 downto -2) := "110011";
    variable c9_r : ufixed(3 downto -2);
    variable c9_v : std_ulogic_vector(5 downto 0);
    constant c10_a : ufixed(3 downto -2) := "1UX0Z1";
    constant c10_b : ufixed(3 downto -2) := "0101HL";
    variable c10_r : ufixed(3 downto -2);
    variable c10_v : std_ulogic_vector(5 downto 0);
    constant c11_a : ufixed(3 downto -2) := "-10WLH";
    constant c11_b : ufixed(3 downto -2) := "H1-0XZ";
    variable c11_r : ufixed(3 downto -2);
    variable c11_v : std_ulogic_vector(5 downto 0);
    constant c12_a : ufixed(3 downto -2) := "ZZZZZZ";
    constant c12_b : ufixed(3 downto -2) := "UUUUUU";
    variable c12_r : ufixed(3 downto -2);
    variable c12_v : std_ulogic_vector(5 downto 0);
    constant c13_a : ufixed(3 downto -2) := "011010";
    constant c13_b : ufixed(3 downto -2) := "110011";
    variable c13_r : ufixed(3 downto -2);
    variable c13_v : std_ulogic_vector(5 downto 0);
    constant c14_a : ufixed(3 downto -2) := "1UX0Z1";
    constant c14_b : ufixed(3 downto -2) := "0101HL";
    variable c14_r : ufixed(3 downto -2);
    variable c14_v : std_ulogic_vector(5 downto 0);
    constant c15_a : ufixed(3 downto -2) := "-10WLH";
    constant c15_b : ufixed(3 downto -2) := "H1-0XZ";
    variable c15_r : ufixed(3 downto -2);
    variable c15_v : std_ulogic_vector(5 downto 0);
    constant c16_a : ufixed(3 downto -2) := "ZZZZZZ";
    constant c16_b : ufixed(3 downto -2) := "UUUUUU";
    variable c16_r : ufixed(3 downto -2);
    variable c16_v : std_ulogic_vector(5 downto 0);
    constant c17_a : ufixed(3 downto -2) := "011010";
    constant c17_b : ufixed(3 downto -2) := "110011";
    variable c17_r : ufixed(3 downto -2);
    variable c17_v : std_ulogic_vector(5 downto 0);
    constant c18_a : ufixed(3 downto -2) := "1UX0Z1";
    constant c18_b : ufixed(3 downto -2) := "0101HL";
    variable c18_r : ufixed(3 downto -2);
    variable c18_v : std_ulogic_vector(5 downto 0);
    constant c19_a : ufixed(3 downto -2) := "-10WLH";
    constant c19_b : ufixed(3 downto -2) := "H1-0XZ";
    variable c19_r : ufixed(3 downto -2);
    variable c19_v : std_ulogic_vector(5 downto 0);
    constant c20_a : ufixed(3 downto -2) := "ZZZZZZ";
    constant c20_b : ufixed(3 downto -2) := "UUUUUU";
    variable c20_r : ufixed(3 downto -2);
    variable c20_v : std_ulogic_vector(5 downto 0);
    constant c21_a : ufixed(3 downto -2) := "011010";
    constant c21_b : ufixed(3 downto -2) := "110011";
    variable c21_r : ufixed(3 downto -2);
    variable c21_v : std_ulogic_vector(5 downto 0);
    constant c22_a : ufixed(3 downto -2) := "1UX0Z1";
    constant c22_b : ufixed(3 downto -2) := "0101HL";
    variable c22_r : ufixed(3 downto -2);
    variable c22_v : std_ulogic_vector(5 downto 0);
    constant c23_a : ufixed(3 downto -2) := "-10WLH";
    constant c23_b : ufixed(3 downto -2) := "H1-0XZ";
    variable c23_r : ufixed(3 downto -2);
    variable c23_v : std_ulogic_vector(5 downto 0);
    constant c24_a : ufixed(3 downto -2) := "ZZZZZZ";
    constant c24_b : ufixed(3 downto -2) := "UUUUUU";
    variable c24_r : ufixed(3 downto -2);
    variable c24_v : std_ulogic_vector(5 downto 0);
    constant c25_a : ufixed(3 downto -2) := "011010";
    variable c25_r : ufixed(3 downto -2);
    variable c25_v : std_ulogic_vector(5 downto 0);
    constant c26_a : ufixed(3 downto -2) := "1UX0Z1";
    variable c26_r : ufixed(3 downto -2);
    variable c26_v : std_ulogic_vector(5 downto 0);
    constant c27_a : ufixed(3 downto -2) := "-10WLH";
    variable c27_r : ufixed(3 downto -2);
    variable c27_v : std_ulogic_vector(5 downto 0);
    constant c28_a : ufixed(3 downto -2) := "011010";
    constant c28_b : ufixed(2 downto -3) := "011010";
    variable c28_r : ufixed(3 downto -2);
    variable c28_v : std_ulogic_vector(5 downto 0);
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
    -- case 1: ufixed "011010" and "110011" = "010010"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c1_r := c1_a and c1_b;
    c1_v(5) := c1_r(3); c1_v(4) := c1_r(2); c1_v(3) := c1_r(1); c1_v(2) := c1_r(0); c1_v(1) := c1_r(-1); c1_v(0) := c1_r(-2);
    chkv(c1_v, "010010", "case 1 ufixed 011010 and 110011");
    -- case 2: ufixed "1UX0Z1" and "0101HL" = "0U00X0"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c2_r := c2_a and c2_b;
    c2_v(5) := c2_r(3); c2_v(4) := c2_r(2); c2_v(3) := c2_r(1); c2_v(2) := c2_r(0); c2_v(1) := c2_r(-1); c2_v(0) := c2_r(-2);
    chkv(c2_v, "0U00X0", "case 2 ufixed 1UX0Z1 and 0101HL");
    -- case 3: ufixed "-10WLH" and "H1-0XZ" = "X1000X"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c3_r := c3_a and c3_b;
    c3_v(5) := c3_r(3); c3_v(4) := c3_r(2); c3_v(3) := c3_r(1); c3_v(2) := c3_r(0); c3_v(1) := c3_r(-1); c3_v(0) := c3_r(-2);
    chkv(c3_v, "X1000X", "case 3 ufixed -10WLH and H1-0XZ");
    -- case 4: ufixed "ZZZZZZ" and "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c4_r := c4_a and c4_b;
    c4_v(5) := c4_r(3); c4_v(4) := c4_r(2); c4_v(3) := c4_r(1); c4_v(2) := c4_r(0); c4_v(1) := c4_r(-1); c4_v(0) := c4_r(-2);
    chkv(c4_v, "UUUUUU", "case 4 ufixed ZZZZZZ and UUUUUU");
    -- case 5: ufixed "011010" or "110011" = "111011"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c5_r := c5_a or c5_b;
    c5_v(5) := c5_r(3); c5_v(4) := c5_r(2); c5_v(3) := c5_r(1); c5_v(2) := c5_r(0); c5_v(1) := c5_r(-1); c5_v(0) := c5_r(-2);
    chkv(c5_v, "111011", "case 5 ufixed 011010 or 110011");
    -- case 6: ufixed "1UX0Z1" or "0101HL" = "11X111"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c6_r := c6_a or c6_b;
    c6_v(5) := c6_r(3); c6_v(4) := c6_r(2); c6_v(3) := c6_r(1); c6_v(2) := c6_r(0); c6_v(1) := c6_r(-1); c6_v(0) := c6_r(-2);
    chkv(c6_v, "11X111", "case 6 ufixed 1UX0Z1 or 0101HL");
    -- case 7: ufixed "-10WLH" or "H1-0XZ" = "11XXX1"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c7_r := c7_a or c7_b;
    c7_v(5) := c7_r(3); c7_v(4) := c7_r(2); c7_v(3) := c7_r(1); c7_v(2) := c7_r(0); c7_v(1) := c7_r(-1); c7_v(0) := c7_r(-2);
    chkv(c7_v, "11XXX1", "case 7 ufixed -10WLH or H1-0XZ");
    -- case 8: ufixed "ZZZZZZ" or "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c8_r := c8_a or c8_b;
    c8_v(5) := c8_r(3); c8_v(4) := c8_r(2); c8_v(3) := c8_r(1); c8_v(2) := c8_r(0); c8_v(1) := c8_r(-1); c8_v(0) := c8_r(-2);
    chkv(c8_v, "UUUUUU", "case 8 ufixed ZZZZZZ or UUUUUU");
    -- case 9: ufixed "011010" nand "110011" = "101101"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c9_r := c9_a nand c9_b;
    c9_v(5) := c9_r(3); c9_v(4) := c9_r(2); c9_v(3) := c9_r(1); c9_v(2) := c9_r(0); c9_v(1) := c9_r(-1); c9_v(0) := c9_r(-2);
    chkv(c9_v, "101101", "case 9 ufixed 011010 nand 110011");
    -- case 10: ufixed "1UX0Z1" nand "0101HL" = "1U11X1"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c10_r := c10_a nand c10_b;
    c10_v(5) := c10_r(3); c10_v(4) := c10_r(2); c10_v(3) := c10_r(1); c10_v(2) := c10_r(0); c10_v(1) := c10_r(-1); c10_v(0) := c10_r(-2);
    chkv(c10_v, "1U11X1", "case 10 ufixed 1UX0Z1 nand 0101HL");
    -- case 11: ufixed "-10WLH" nand "H1-0XZ" = "X0111X"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c11_r := c11_a nand c11_b;
    c11_v(5) := c11_r(3); c11_v(4) := c11_r(2); c11_v(3) := c11_r(1); c11_v(2) := c11_r(0); c11_v(1) := c11_r(-1); c11_v(0) := c11_r(-2);
    chkv(c11_v, "X0111X", "case 11 ufixed -10WLH nand H1-0XZ");
    -- case 12: ufixed "ZZZZZZ" nand "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c12_r := c12_a nand c12_b;
    c12_v(5) := c12_r(3); c12_v(4) := c12_r(2); c12_v(3) := c12_r(1); c12_v(2) := c12_r(0); c12_v(1) := c12_r(-1); c12_v(0) := c12_r(-2);
    chkv(c12_v, "UUUUUU", "case 12 ufixed ZZZZZZ nand UUUUUU");
    -- case 13: ufixed "011010" nor "110011" = "000100"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c13_r := c13_a nor c13_b;
    c13_v(5) := c13_r(3); c13_v(4) := c13_r(2); c13_v(3) := c13_r(1); c13_v(2) := c13_r(0); c13_v(1) := c13_r(-1); c13_v(0) := c13_r(-2);
    chkv(c13_v, "000100", "case 13 ufixed 011010 nor 110011");
    -- case 14: ufixed "1UX0Z1" nor "0101HL" = "00X000"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c14_r := c14_a nor c14_b;
    c14_v(5) := c14_r(3); c14_v(4) := c14_r(2); c14_v(3) := c14_r(1); c14_v(2) := c14_r(0); c14_v(1) := c14_r(-1); c14_v(0) := c14_r(-2);
    chkv(c14_v, "00X000", "case 14 ufixed 1UX0Z1 nor 0101HL");
    -- case 15: ufixed "-10WLH" nor "H1-0XZ" = "00XXX0"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c15_r := c15_a nor c15_b;
    c15_v(5) := c15_r(3); c15_v(4) := c15_r(2); c15_v(3) := c15_r(1); c15_v(2) := c15_r(0); c15_v(1) := c15_r(-1); c15_v(0) := c15_r(-2);
    chkv(c15_v, "00XXX0", "case 15 ufixed -10WLH nor H1-0XZ");
    -- case 16: ufixed "ZZZZZZ" nor "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c16_r := c16_a nor c16_b;
    c16_v(5) := c16_r(3); c16_v(4) := c16_r(2); c16_v(3) := c16_r(1); c16_v(2) := c16_r(0); c16_v(1) := c16_r(-1); c16_v(0) := c16_r(-2);
    chkv(c16_v, "UUUUUU", "case 16 ufixed ZZZZZZ nor UUUUUU");
    -- case 17: ufixed "011010" xor "110011" = "101001"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c17_r := c17_a xor c17_b;
    c17_v(5) := c17_r(3); c17_v(4) := c17_r(2); c17_v(3) := c17_r(1); c17_v(2) := c17_r(0); c17_v(1) := c17_r(-1); c17_v(0) := c17_r(-2);
    chkv(c17_v, "101001", "case 17 ufixed 011010 xor 110011");
    -- case 18: ufixed "1UX0Z1" xor "0101HL" = "1UX1X1"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c18_r := c18_a xor c18_b;
    c18_v(5) := c18_r(3); c18_v(4) := c18_r(2); c18_v(3) := c18_r(1); c18_v(2) := c18_r(0); c18_v(1) := c18_r(-1); c18_v(0) := c18_r(-2);
    chkv(c18_v, "1UX1X1", "case 18 ufixed 1UX0Z1 xor 0101HL");
    -- case 19: ufixed "-10WLH" xor "H1-0XZ" = "X0XXXX"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c19_r := c19_a xor c19_b;
    c19_v(5) := c19_r(3); c19_v(4) := c19_r(2); c19_v(3) := c19_r(1); c19_v(2) := c19_r(0); c19_v(1) := c19_r(-1); c19_v(0) := c19_r(-2);
    chkv(c19_v, "X0XXXX", "case 19 ufixed -10WLH xor H1-0XZ");
    -- case 20: ufixed "ZZZZZZ" xor "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c20_r := c20_a xor c20_b;
    c20_v(5) := c20_r(3); c20_v(4) := c20_r(2); c20_v(3) := c20_r(1); c20_v(2) := c20_r(0); c20_v(1) := c20_r(-1); c20_v(0) := c20_r(-2);
    chkv(c20_v, "UUUUUU", "case 20 ufixed ZZZZZZ xor UUUUUU");
    -- case 21: ufixed "011010" xnor "110011" = "010110"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c21_r := c21_a xnor c21_b;
    c21_v(5) := c21_r(3); c21_v(4) := c21_r(2); c21_v(3) := c21_r(1); c21_v(2) := c21_r(0); c21_v(1) := c21_r(-1); c21_v(0) := c21_r(-2);
    chkv(c21_v, "010110", "case 21 ufixed 011010 xnor 110011");
    -- case 22: ufixed "1UX0Z1" xnor "0101HL" = "0UX0X0"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c22_r := c22_a xnor c22_b;
    c22_v(5) := c22_r(3); c22_v(4) := c22_r(2); c22_v(3) := c22_r(1); c22_v(2) := c22_r(0); c22_v(1) := c22_r(-1); c22_v(0) := c22_r(-2);
    chkv(c22_v, "0UX0X0", "case 22 ufixed 1UX0Z1 xnor 0101HL");
    -- case 23: ufixed "-10WLH" xnor "H1-0XZ" = "X1XXXX"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c23_r := c23_a xnor c23_b;
    c23_v(5) := c23_r(3); c23_v(4) := c23_r(2); c23_v(3) := c23_r(1); c23_v(2) := c23_r(0); c23_v(1) := c23_r(-1); c23_v(0) := c23_r(-2);
    chkv(c23_v, "X1XXXX", "case 23 ufixed -10WLH xnor H1-0XZ");
    -- case 24: ufixed "ZZZZZZ" xnor "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c24_r := c24_a xnor c24_b;
    c24_v(5) := c24_r(3); c24_v(4) := c24_r(2); c24_v(3) := c24_r(1); c24_v(2) := c24_r(0); c24_v(1) := c24_r(-1); c24_v(0) := c24_r(-2);
    chkv(c24_v, "UUUUUU", "case 24 ufixed ZZZZZZ xnor UUUUUU");
    -- case 25: not ufixed "011010" = "100101"
    -- body :1267-1272 / :1364-1369: not to_sulv(L); not_table std_logic_1164-body :166-170
    c25_r := not c25_a;
    c25_v(5) := c25_r(3); c25_v(4) := c25_r(2); c25_v(3) := c25_r(1); c25_v(2) := c25_r(0); c25_v(1) := c25_r(-1); c25_v(0) := c25_r(-2);
    chkv(c25_v, "100101", "case 25 ufixed not 011010");
    -- case 26: not ufixed "1UX0Z1" = "0UX1X0"
    -- body :1267-1272 / :1364-1369: not to_sulv(L); not_table std_logic_1164-body :166-170
    c26_r := not c26_a;
    c26_v(5) := c26_r(3); c26_v(4) := c26_r(2); c26_v(3) := c26_r(1); c26_v(2) := c26_r(0); c26_v(1) := c26_r(-1); c26_v(0) := c26_r(-2);
    chkv(c26_v, "0UX1X0", "case 26 ufixed not 1UX0Z1");
    -- case 27: not ufixed "-10WLH" = "X01X10"
    -- body :1267-1272 / :1364-1369: not to_sulv(L); not_table std_logic_1164-body :166-170
    c27_r := not c27_a;
    c27_v(5) := c27_r(3); c27_v(4) := c27_r(2); c27_v(3) := c27_r(1); c27_v(2) := c27_r(0); c27_v(1) := c27_r(-1); c27_v(0) := c27_r(-2);
    chkv(c27_v, "X01X10", "case 27 ufixed not -10WLH");
    -- case 28: ufixed and with L bounds (3 downto -2) /= R bounds (2 downto -3)
    -- body :1274-1287: bounds differ -> warning and RESULT := (others => X), result has the range of L (:1286)
    c28_r := c28_a and c28_b;
    c28_v(5) := c28_r(3); c28_v(4) := c28_r(2); c28_v(3) := c28_r(1); c28_v(2) := c28_r(0); c28_v(1) := c28_r(-1); c28_v(0) := c28_r(-2);
    chkv(c28_v, "XXXXXX", "case 28 ufixed and with different bounds");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
