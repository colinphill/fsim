-- fsim: top=e2_audit_fixed_misc_10(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: logical operators and or nand nor xor xnor not
-- (vector, mixed std_ulogic and unary reduction forms, body :1267-1786) for ufixed and sfixed. Expected values are derived
-- sfixed vector forms. from the body text and std_logic_1164-body tables cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_10 is
end entity;

architecture audit of e2_audit_fixed_misc_10 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c77_a : sfixed(3 downto -2) := "011010";
    constant c77_b : sfixed(3 downto -2) := "110011";
    variable c77_r : sfixed(3 downto -2);
    variable c77_v : std_ulogic_vector(5 downto 0);
    constant c78_a : sfixed(3 downto -2) := "1UX0Z1";
    constant c78_b : sfixed(3 downto -2) := "0101HL";
    variable c78_r : sfixed(3 downto -2);
    variable c78_v : std_ulogic_vector(5 downto 0);
    constant c79_a : sfixed(3 downto -2) := "-10WLH";
    constant c79_b : sfixed(3 downto -2) := "H1-0XZ";
    variable c79_r : sfixed(3 downto -2);
    variable c79_v : std_ulogic_vector(5 downto 0);
    constant c80_a : sfixed(3 downto -2) := "ZZZZZZ";
    constant c80_b : sfixed(3 downto -2) := "UUUUUU";
    variable c80_r : sfixed(3 downto -2);
    variable c80_v : std_ulogic_vector(5 downto 0);
    constant c81_a : sfixed(3 downto -2) := "011010";
    constant c81_b : sfixed(3 downto -2) := "110011";
    variable c81_r : sfixed(3 downto -2);
    variable c81_v : std_ulogic_vector(5 downto 0);
    constant c82_a : sfixed(3 downto -2) := "1UX0Z1";
    constant c82_b : sfixed(3 downto -2) := "0101HL";
    variable c82_r : sfixed(3 downto -2);
    variable c82_v : std_ulogic_vector(5 downto 0);
    constant c83_a : sfixed(3 downto -2) := "-10WLH";
    constant c83_b : sfixed(3 downto -2) := "H1-0XZ";
    variable c83_r : sfixed(3 downto -2);
    variable c83_v : std_ulogic_vector(5 downto 0);
    constant c84_a : sfixed(3 downto -2) := "ZZZZZZ";
    constant c84_b : sfixed(3 downto -2) := "UUUUUU";
    variable c84_r : sfixed(3 downto -2);
    variable c84_v : std_ulogic_vector(5 downto 0);
    constant c85_a : sfixed(3 downto -2) := "011010";
    constant c85_b : sfixed(3 downto -2) := "110011";
    variable c85_r : sfixed(3 downto -2);
    variable c85_v : std_ulogic_vector(5 downto 0);
    constant c86_a : sfixed(3 downto -2) := "1UX0Z1";
    constant c86_b : sfixed(3 downto -2) := "0101HL";
    variable c86_r : sfixed(3 downto -2);
    variable c86_v : std_ulogic_vector(5 downto 0);
    constant c87_a : sfixed(3 downto -2) := "-10WLH";
    constant c87_b : sfixed(3 downto -2) := "H1-0XZ";
    variable c87_r : sfixed(3 downto -2);
    variable c87_v : std_ulogic_vector(5 downto 0);
    constant c88_a : sfixed(3 downto -2) := "ZZZZZZ";
    constant c88_b : sfixed(3 downto -2) := "UUUUUU";
    variable c88_r : sfixed(3 downto -2);
    variable c88_v : std_ulogic_vector(5 downto 0);
    constant c89_a : sfixed(3 downto -2) := "011010";
    constant c89_b : sfixed(3 downto -2) := "110011";
    variable c89_r : sfixed(3 downto -2);
    variable c89_v : std_ulogic_vector(5 downto 0);
    constant c90_a : sfixed(3 downto -2) := "1UX0Z1";
    constant c90_b : sfixed(3 downto -2) := "0101HL";
    variable c90_r : sfixed(3 downto -2);
    variable c90_v : std_ulogic_vector(5 downto 0);
    constant c91_a : sfixed(3 downto -2) := "-10WLH";
    constant c91_b : sfixed(3 downto -2) := "H1-0XZ";
    variable c91_r : sfixed(3 downto -2);
    variable c91_v : std_ulogic_vector(5 downto 0);
    constant c92_a : sfixed(3 downto -2) := "ZZZZZZ";
    constant c92_b : sfixed(3 downto -2) := "UUUUUU";
    variable c92_r : sfixed(3 downto -2);
    variable c92_v : std_ulogic_vector(5 downto 0);
    constant c93_a : sfixed(3 downto -2) := "011010";
    constant c93_b : sfixed(3 downto -2) := "110011";
    variable c93_r : sfixed(3 downto -2);
    variable c93_v : std_ulogic_vector(5 downto 0);
    constant c94_a : sfixed(3 downto -2) := "1UX0Z1";
    constant c94_b : sfixed(3 downto -2) := "0101HL";
    variable c94_r : sfixed(3 downto -2);
    variable c94_v : std_ulogic_vector(5 downto 0);
    constant c95_a : sfixed(3 downto -2) := "-10WLH";
    constant c95_b : sfixed(3 downto -2) := "H1-0XZ";
    variable c95_r : sfixed(3 downto -2);
    variable c95_v : std_ulogic_vector(5 downto 0);
    constant c96_a : sfixed(3 downto -2) := "ZZZZZZ";
    constant c96_b : sfixed(3 downto -2) := "UUUUUU";
    variable c96_r : sfixed(3 downto -2);
    variable c96_v : std_ulogic_vector(5 downto 0);
    constant c97_a : sfixed(3 downto -2) := "011010";
    constant c97_b : sfixed(3 downto -2) := "110011";
    variable c97_r : sfixed(3 downto -2);
    variable c97_v : std_ulogic_vector(5 downto 0);
    constant c98_a : sfixed(3 downto -2) := "1UX0Z1";
    constant c98_b : sfixed(3 downto -2) := "0101HL";
    variable c98_r : sfixed(3 downto -2);
    variable c98_v : std_ulogic_vector(5 downto 0);
    constant c99_a : sfixed(3 downto -2) := "-10WLH";
    constant c99_b : sfixed(3 downto -2) := "H1-0XZ";
    variable c99_r : sfixed(3 downto -2);
    variable c99_v : std_ulogic_vector(5 downto 0);
    constant c100_a : sfixed(3 downto -2) := "ZZZZZZ";
    constant c100_b : sfixed(3 downto -2) := "UUUUUU";
    variable c100_r : sfixed(3 downto -2);
    variable c100_v : std_ulogic_vector(5 downto 0);
    constant c101_a : sfixed(3 downto -2) := "011010";
    variable c101_r : sfixed(3 downto -2);
    variable c101_v : std_ulogic_vector(5 downto 0);
    constant c102_a : sfixed(3 downto -2) := "1UX0Z1";
    variable c102_r : sfixed(3 downto -2);
    variable c102_v : std_ulogic_vector(5 downto 0);
    constant c103_a : sfixed(3 downto -2) := "-10WLH";
    variable c103_r : sfixed(3 downto -2);
    variable c103_v : std_ulogic_vector(5 downto 0);
    constant c104_a : sfixed(3 downto -2) := "011010";
    constant c104_b : sfixed(2 downto -3) := "011010";
    variable c104_r : sfixed(3 downto -2);
    variable c104_v : std_ulogic_vector(5 downto 0);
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
    -- case 77: sfixed "011010" and "110011" = "010010"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c77_r := c77_a and c77_b;
    c77_v(5) := c77_r(3); c77_v(4) := c77_r(2); c77_v(3) := c77_r(1); c77_v(2) := c77_r(0); c77_v(1) := c77_r(-1); c77_v(0) := c77_r(-2);
    chkv(c77_v, "010010", "case 77 sfixed 011010 and 110011");
    -- case 78: sfixed "1UX0Z1" and "0101HL" = "0U00X0"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c78_r := c78_a and c78_b;
    c78_v(5) := c78_r(3); c78_v(4) := c78_r(2); c78_v(3) := c78_r(1); c78_v(2) := c78_r(0); c78_v(1) := c78_r(-1); c78_v(0) := c78_r(-2);
    chkv(c78_v, "0U00X0", "case 78 sfixed 1UX0Z1 and 0101HL");
    -- case 79: sfixed "-10WLH" and "H1-0XZ" = "X1000X"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c79_r := c79_a and c79_b;
    c79_v(5) := c79_r(3); c79_v(4) := c79_r(2); c79_v(3) := c79_r(1); c79_v(2) := c79_r(0); c79_v(1) := c79_r(-1); c79_v(0) := c79_r(-2);
    chkv(c79_v, "X1000X", "case 79 sfixed -10WLH and H1-0XZ");
    -- case 80: sfixed "ZZZZZZ" and "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c80_r := c80_a and c80_b;
    c80_v(5) := c80_r(3); c80_v(4) := c80_r(2); c80_v(3) := c80_r(1); c80_v(2) := c80_r(0); c80_v(1) := c80_r(-1); c80_v(0) := c80_r(-2);
    chkv(c80_v, "UUUUUU", "case 80 sfixed ZZZZZZ and UUUUUU");
    -- case 81: sfixed "011010" or "110011" = "111011"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c81_r := c81_a or c81_b;
    c81_v(5) := c81_r(3); c81_v(4) := c81_r(2); c81_v(3) := c81_r(1); c81_v(2) := c81_r(0); c81_v(1) := c81_r(-1); c81_v(0) := c81_r(-2);
    chkv(c81_v, "111011", "case 81 sfixed 011010 or 110011");
    -- case 82: sfixed "1UX0Z1" or "0101HL" = "11X111"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c82_r := c82_a or c82_b;
    c82_v(5) := c82_r(3); c82_v(4) := c82_r(2); c82_v(3) := c82_r(1); c82_v(2) := c82_r(0); c82_v(1) := c82_r(-1); c82_v(0) := c82_r(-2);
    chkv(c82_v, "11X111", "case 82 sfixed 1UX0Z1 or 0101HL");
    -- case 83: sfixed "-10WLH" or "H1-0XZ" = "11XXX1"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c83_r := c83_a or c83_b;
    c83_v(5) := c83_r(3); c83_v(4) := c83_r(2); c83_v(3) := c83_r(1); c83_v(2) := c83_r(0); c83_v(1) := c83_r(-1); c83_v(0) := c83_r(-2);
    chkv(c83_v, "11XXX1", "case 83 sfixed -10WLH or H1-0XZ");
    -- case 84: sfixed "ZZZZZZ" or "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c84_r := c84_a or c84_b;
    c84_v(5) := c84_r(3); c84_v(4) := c84_r(2); c84_v(3) := c84_r(1); c84_v(2) := c84_r(0); c84_v(1) := c84_r(-1); c84_v(0) := c84_r(-2);
    chkv(c84_v, "UUUUUU", "case 84 sfixed ZZZZZZ or UUUUUU");
    -- case 85: sfixed "011010" nand "110011" = "101101"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c85_r := c85_a nand c85_b;
    c85_v(5) := c85_r(3); c85_v(4) := c85_r(2); c85_v(3) := c85_r(1); c85_v(2) := c85_r(0); c85_v(1) := c85_r(-1); c85_v(0) := c85_r(-2);
    chkv(c85_v, "101101", "case 85 sfixed 011010 nand 110011");
    -- case 86: sfixed "1UX0Z1" nand "0101HL" = "1U11X1"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c86_r := c86_a nand c86_b;
    c86_v(5) := c86_r(3); c86_v(4) := c86_r(2); c86_v(3) := c86_r(1); c86_v(2) := c86_r(0); c86_v(1) := c86_r(-1); c86_v(0) := c86_r(-2);
    chkv(c86_v, "1U11X1", "case 86 sfixed 1UX0Z1 nand 0101HL");
    -- case 87: sfixed "-10WLH" nand "H1-0XZ" = "X0111X"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c87_r := c87_a nand c87_b;
    c87_v(5) := c87_r(3); c87_v(4) := c87_r(2); c87_v(3) := c87_r(1); c87_v(2) := c87_r(0); c87_v(1) := c87_r(-1); c87_v(0) := c87_r(-2);
    chkv(c87_v, "X0111X", "case 87 sfixed -10WLH nand H1-0XZ");
    -- case 88: sfixed "ZZZZZZ" nand "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c88_r := c88_a nand c88_b;
    c88_v(5) := c88_r(3); c88_v(4) := c88_r(2); c88_v(3) := c88_r(1); c88_v(2) := c88_r(0); c88_v(1) := c88_r(-1); c88_v(0) := c88_r(-2);
    chkv(c88_v, "UUUUUU", "case 88 sfixed ZZZZZZ nand UUUUUU");
    -- case 89: sfixed "011010" nor "110011" = "000100"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c89_r := c89_a nor c89_b;
    c89_v(5) := c89_r(3); c89_v(4) := c89_r(2); c89_v(3) := c89_r(1); c89_v(2) := c89_r(0); c89_v(1) := c89_r(-1); c89_v(0) := c89_r(-2);
    chkv(c89_v, "000100", "case 89 sfixed 011010 nor 110011");
    -- case 90: sfixed "1UX0Z1" nor "0101HL" = "00X000"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c90_r := c90_a nor c90_b;
    c90_v(5) := c90_r(3); c90_v(4) := c90_r(2); c90_v(3) := c90_r(1); c90_v(2) := c90_r(0); c90_v(1) := c90_r(-1); c90_v(0) := c90_r(-2);
    chkv(c90_v, "00X000", "case 90 sfixed 1UX0Z1 nor 0101HL");
    -- case 91: sfixed "-10WLH" nor "H1-0XZ" = "00XXX0"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c91_r := c91_a nor c91_b;
    c91_v(5) := c91_r(3); c91_v(4) := c91_r(2); c91_v(3) := c91_r(1); c91_v(2) := c91_r(0); c91_v(1) := c91_r(-1); c91_v(0) := c91_r(-2);
    chkv(c91_v, "00XXX0", "case 91 sfixed -10WLH nor H1-0XZ");
    -- case 92: sfixed "ZZZZZZ" nor "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c92_r := c92_a nor c92_b;
    c92_v(5) := c92_r(3); c92_v(4) := c92_r(2); c92_v(3) := c92_r(1); c92_v(2) := c92_r(0); c92_v(1) := c92_r(-1); c92_v(0) := c92_r(-2);
    chkv(c92_v, "UUUUUU", "case 92 sfixed ZZZZZZ nor UUUUUU");
    -- case 93: sfixed "011010" xor "110011" = "101001"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c93_r := c93_a xor c93_b;
    c93_v(5) := c93_r(3); c93_v(4) := c93_r(2); c93_v(3) := c93_r(1); c93_v(2) := c93_r(0); c93_v(1) := c93_r(-1); c93_v(0) := c93_r(-2);
    chkv(c93_v, "101001", "case 93 sfixed 011010 xor 110011");
    -- case 94: sfixed "1UX0Z1" xor "0101HL" = "1UX1X1"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c94_r := c94_a xor c94_b;
    c94_v(5) := c94_r(3); c94_v(4) := c94_r(2); c94_v(3) := c94_r(1); c94_v(2) := c94_r(0); c94_v(1) := c94_r(-1); c94_v(0) := c94_r(-2);
    chkv(c94_v, "1UX1X1", "case 94 sfixed 1UX0Z1 xor 0101HL");
    -- case 95: sfixed "-10WLH" xor "H1-0XZ" = "X0XXXX"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c95_r := c95_a xor c95_b;
    c95_v(5) := c95_r(3); c95_v(4) := c95_r(2); c95_v(3) := c95_r(1); c95_v(2) := c95_r(0); c95_v(1) := c95_r(-1); c95_v(0) := c95_r(-2);
    chkv(c95_v, "X0XXXX", "case 95 sfixed -10WLH xor H1-0XZ");
    -- case 96: sfixed "ZZZZZZ" xor "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c96_r := c96_a xor c96_b;
    c96_v(5) := c96_r(3); c96_v(4) := c96_r(2); c96_v(3) := c96_r(1); c96_v(2) := c96_r(0); c96_v(1) := c96_r(-1); c96_v(0) := c96_r(-2);
    chkv(c96_v, "UUUUUU", "case 96 sfixed ZZZZZZ xor UUUUUU");
    -- case 97: sfixed "011010" xnor "110011" = "010110"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c97_r := c97_a xnor c97_b;
    c97_v(5) := c97_r(3); c97_v(4) := c97_r(2); c97_v(3) := c97_r(1); c97_v(2) := c97_r(0); c97_v(1) := c97_r(-1); c97_v(0) := c97_r(-2);
    chkv(c97_v, "010110", "case 97 sfixed 011010 xnor 110011");
    -- case 98: sfixed "1UX0Z1" xnor "0101HL" = "0UX0X0"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c98_r := c98_a xnor c98_b;
    c98_v(5) := c98_r(3); c98_v(4) := c98_r(2); c98_v(3) := c98_r(1); c98_v(2) := c98_r(0); c98_v(1) := c98_r(-1); c98_v(0) := c98_r(-2);
    chkv(c98_v, "0UX0X0", "case 98 sfixed 1UX0Z1 xnor 0101HL");
    -- case 99: sfixed "-10WLH" xnor "H1-0XZ" = "X1XXXX"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c99_r := c99_a xnor c99_b;
    c99_v(5) := c99_r(3); c99_v(4) := c99_r(2); c99_v(3) := c99_r(1); c99_v(2) := c99_r(0); c99_v(1) := c99_r(-1); c99_v(0) := c99_r(-2);
    chkv(c99_v, "X1XXXX", "case 99 sfixed -10WLH xnor H1-0XZ");
    -- case 100: sfixed "ZZZZZZ" xnor "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c100_r := c100_a xnor c100_b;
    c100_v(5) := c100_r(3); c100_v(4) := c100_r(2); c100_v(3) := c100_r(1); c100_v(2) := c100_r(0); c100_v(1) := c100_r(-1); c100_v(0) := c100_r(-2);
    chkv(c100_v, "UUUUUU", "case 100 sfixed ZZZZZZ xnor UUUUUU");
    -- case 101: not sfixed "011010" = "100101"
    -- body :1267-1272 / :1364-1369: not to_sulv(L); not_table std_logic_1164-body :166-170
    c101_r := not c101_a;
    c101_v(5) := c101_r(3); c101_v(4) := c101_r(2); c101_v(3) := c101_r(1); c101_v(2) := c101_r(0); c101_v(1) := c101_r(-1); c101_v(0) := c101_r(-2);
    chkv(c101_v, "100101", "case 101 sfixed not 011010");
    -- case 102: not sfixed "1UX0Z1" = "0UX1X0"
    -- body :1267-1272 / :1364-1369: not to_sulv(L); not_table std_logic_1164-body :166-170
    c102_r := not c102_a;
    c102_v(5) := c102_r(3); c102_v(4) := c102_r(2); c102_v(3) := c102_r(1); c102_v(2) := c102_r(0); c102_v(1) := c102_r(-1); c102_v(0) := c102_r(-2);
    chkv(c102_v, "0UX1X0", "case 102 sfixed not 1UX0Z1");
    -- case 103: not sfixed "-10WLH" = "X01X10"
    -- body :1267-1272 / :1364-1369: not to_sulv(L); not_table std_logic_1164-body :166-170
    c103_r := not c103_a;
    c103_v(5) := c103_r(3); c103_v(4) := c103_r(2); c103_v(3) := c103_r(1); c103_v(2) := c103_r(0); c103_v(1) := c103_r(-1); c103_v(0) := c103_r(-2);
    chkv(c103_v, "X01X10", "case 103 sfixed not -10WLH");
    -- case 104: sfixed and with L bounds (3 downto -2) /= R bounds (2 downto -3)
    -- body :1274-1287: bounds differ -> warning and RESULT := (others => X), result has the range of L (:1286)
    c104_r := c104_a and c104_b;
    c104_v(5) := c104_r(3); c104_v(4) := c104_r(2); c104_v(3) := c104_r(1); c104_v(2) := c104_r(0); c104_v(1) := c104_r(-1); c104_v(0) := c104_r(-2);
    chkv(c104_v, "XXXXXX", "case 104 sfixed and with different bounds");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
