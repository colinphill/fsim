-- fsim: top=e2_audit_fixed_misc_14(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: the matching ordering operators ?< ?<= ?> ?>=
-- (body :1830-1912, :1956-2038) with the numeric_std ordering. Expected values are derived from the cited text,
-- ufixed operands only. never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_14 is
end entity;

architecture audit of e2_audit_fixed_misc_14 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c60_a : ufixed(3 downto -2) := "011010";
    constant c60_b : ufixed(1 downto -1) := "110";
    variable c60_u : std_ulogic;
    constant c61_a : ufixed(3 downto -2) := "011010";
    constant c61_b : ufixed(1 downto -1) := "110";
    variable c61_u : std_ulogic;
    constant c62_a : ufixed(3 downto -2) := "011010";
    constant c62_b : ufixed(1 downto -1) := "110";
    variable c62_u : std_ulogic;
    constant c63_a : ufixed(3 downto -2) := "011010";
    constant c63_b : ufixed(1 downto -1) := "110";
    variable c63_u : std_ulogic;
    constant c64_a : ufixed(3 downto -2) := "000110";
    constant c64_b : ufixed(0 downto -1) := "11";
    variable c64_u : std_ulogic;
    constant c65_a : ufixed(3 downto -2) := "000110";
    constant c65_b : ufixed(0 downto -1) := "11";
    variable c65_u : std_ulogic;
    constant c66_a : ufixed(3 downto -2) := "000110";
    constant c66_b : ufixed(0 downto -1) := "11";
    variable c66_u : std_ulogic;
    constant c67_a : ufixed(3 downto -2) := "000110";
    constant c67_b : ufixed(0 downto -1) := "11";
    variable c67_u : std_ulogic;
    constant c68_a : ufixed(3 downto 0) := "1000";
    constant c68_b : ufixed(3 downto 0) := "0111";
    variable c68_u : std_ulogic;
    constant c69_a : ufixed(3 downto 0) := "1000";
    constant c69_b : ufixed(3 downto 0) := "0111";
    variable c69_u : std_ulogic;
    constant c70_a : ufixed(3 downto 0) := "1000";
    constant c70_b : ufixed(3 downto 0) := "0111";
    variable c70_u : std_ulogic;
    constant c71_a : ufixed(3 downto 0) := "1000";
    constant c71_b : ufixed(3 downto 0) := "0111";
    variable c71_u : std_ulogic;
    constant c72_a : ufixed(-1 downto -3) := "101";
    constant c72_b : ufixed(-2 downto -4) := "101";
    variable c72_u : std_ulogic;
    constant c73_a : ufixed(-1 downto -3) := "101";
    constant c73_b : ufixed(-2 downto -4) := "101";
    variable c73_u : std_ulogic;
    constant c74_a : ufixed(-1 downto -3) := "101";
    constant c74_b : ufixed(-2 downto -4) := "101";
    variable c74_u : std_ulogic;
    constant c75_a : ufixed(-1 downto -3) := "101";
    constant c75_b : ufixed(-2 downto -4) := "101";
    variable c75_u : std_ulogic;
    constant c76_a : ufixed(3 downto 0) := "01X1";
    constant c76_b : ufixed(3 downto 0) := "0101";
    variable c76_u : std_ulogic;
    constant c77_a : ufixed(3 downto 0) := "01X1";
    constant c77_b : ufixed(3 downto 0) := "0101";
    variable c77_u : std_ulogic;
    constant c78_a : ufixed(3 downto 0) := "01X1";
    constant c78_b : ufixed(3 downto 0) := "0101";
    variable c78_u : std_ulogic;
    constant c79_a : ufixed(3 downto 0) := "01X1";
    constant c79_b : ufixed(3 downto 0) := "0101";
    variable c79_u : std_ulogic;
    constant c80_a : ufixed(3 downto 0) := "0101";
    constant c80_b : ufixed(3 downto 0) := "01Z1";
    variable c80_u : std_ulogic;
    constant c81_a : ufixed(3 downto 0) := "0101";
    constant c81_b : ufixed(3 downto 0) := "01Z1";
    variable c81_u : std_ulogic;
    constant c82_a : ufixed(3 downto 0) := "0101";
    constant c82_b : ufixed(3 downto 0) := "01Z1";
    variable c82_u : std_ulogic;
    constant c83_a : ufixed(3 downto 0) := "0101";
    constant c83_b : ufixed(3 downto 0) := "01Z1";
    variable c83_u : std_ulogic;
    constant c84_a : ufixed(3 downto 0) := "U101";
    constant c84_b : ufixed(3 downto 0) := "0101";
    variable c84_u : std_ulogic;
    constant c85_a : ufixed(3 downto 0) := "U101";
    constant c85_b : ufixed(3 downto 0) := "0101";
    variable c85_u : std_ulogic;
    constant c86_a : ufixed(3 downto 0) := "U101";
    constant c86_b : ufixed(3 downto 0) := "0101";
    variable c86_u : std_ulogic;
    constant c87_a : ufixed(3 downto 0) := "U101";
    constant c87_b : ufixed(3 downto 0) := "0101";
    variable c87_u : std_ulogic;
    constant c88_a : ufixed(3 downto 0) := "01-1";
    constant c88_b : ufixed(3 downto 0) := "0101";
    variable c88_u : std_ulogic;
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
    -- case 60: ufixed(3 downto -2)="011010" ?< ufixed(1 downto -1)="110" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3
    c60_u := c60_a ?< c60_b;
    chku(c60_u, '0', "case 60 ufixed first pair ?<");
    -- case 61: ufixed(3 downto -2)="011010" ?<= ufixed(1 downto -1)="110" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3
    c61_u := c61_a ?<= c61_b;
    chku(c61_u, '0', "case 61 ufixed first pair ?<=");
    -- case 62: ufixed(3 downto -2)="011010" ?> ufixed(1 downto -1)="110" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3
    c62_u := c62_a ?> c62_b;
    chku(c62_u, '1', "case 62 ufixed first pair ?>");
    -- case 63: ufixed(3 downto -2)="011010" ?>= ufixed(1 downto -1)="110" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3
    c63_u := c63_a ?>= c63_b;
    chku(c63_u, '1', "case 63 ufixed first pair ?>=");
    -- case 64: ufixed(3 downto -2)="000110" ?< ufixed(0 downto -1)="11" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 3/2
    c64_u := c64_a ?< c64_b;
    chku(c64_u, '0', "case 64 ufixed second pair ?<");
    -- case 65: ufixed(3 downto -2)="000110" ?<= ufixed(0 downto -1)="11" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 3/2
    c65_u := c65_a ?<= c65_b;
    chku(c65_u, '1', "case 65 ufixed second pair ?<=");
    -- case 66: ufixed(3 downto -2)="000110" ?> ufixed(0 downto -1)="11" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 3/2
    c66_u := c66_a ?> c66_b;
    chku(c66_u, '0', "case 66 ufixed second pair ?>");
    -- case 67: ufixed(3 downto -2)="000110" ?>= ufixed(0 downto -1)="11" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 3/2
    c67_u := c67_a ?>= c67_b;
    chku(c67_u, '1', "case 67 ufixed second pair ?>=");
    -- case 68: ufixed(3 downto 0)="1000" ?< ufixed(3 downto 0)="0111" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 8 and 7
    c68_u := c68_a ?< c68_b;
    chku(c68_u, '0', "case 68 ufixed high bit ?<");
    -- case 69: ufixed(3 downto 0)="1000" ?<= ufixed(3 downto 0)="0111" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 8 and 7
    c69_u := c69_a ?<= c69_b;
    chku(c69_u, '0', "case 69 ufixed high bit ?<=");
    -- case 70: ufixed(3 downto 0)="1000" ?> ufixed(3 downto 0)="0111" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 8 and 7
    c70_u := c70_a ?> c70_b;
    chku(c70_u, '1', "case 70 ufixed high bit ?>");
    -- case 71: ufixed(3 downto 0)="1000" ?>= ufixed(3 downto 0)="0111" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 8 and 7
    c71_u := c71_a ?>= c71_b;
    chku(c71_u, '1', "case 71 ufixed high bit ?>=");
    -- case 72: ufixed(-1 downto -3)="101" ?< ufixed(-2 downto -4)="101" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 5/8 and 5/16
    c72_u := c72_a ?< c72_b;
    chku(c72_u, '0', "case 72 ufixed negative index only ?<");
    -- case 73: ufixed(-1 downto -3)="101" ?<= ufixed(-2 downto -4)="101" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 5/8 and 5/16
    c73_u := c73_a ?<= c73_b;
    chku(c73_u, '0', "case 73 ufixed negative index only ?<=");
    -- case 74: ufixed(-1 downto -3)="101" ?> ufixed(-2 downto -4)="101" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 5/8 and 5/16
    c74_u := c74_a ?> c74_b;
    chku(c74_u, '1', "case 74 ufixed negative index only ?>");
    -- case 75: ufixed(-1 downto -3)="101" ?>= ufixed(-2 downto -4)="101" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 5/8 and 5/16
    c75_u := c75_a ?>= c75_b;
    chku(c75_u, '1', "case 75 ufixed negative index only ?>=");
    -- case 76: ufixed(3 downto 0)="01X1" ?< ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c76_u := c76_a ?< c76_b;
    chku(c76_u, 'X', "case 76 ufixed X in left ?<");
    -- case 77: ufixed(3 downto 0)="01X1" ?<= ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c77_u := c77_a ?<= c77_b;
    chku(c77_u, 'X', "case 77 ufixed X in left ?<=");
    -- case 78: ufixed(3 downto 0)="01X1" ?> ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c78_u := c78_a ?> c78_b;
    chku(c78_u, 'X', "case 78 ufixed X in left ?>");
    -- case 79: ufixed(3 downto 0)="01X1" ?>= ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c79_u := c79_a ?>= c79_b;
    chku(c79_u, 'X', "case 79 ufixed X in left ?>=");
    -- case 80: ufixed(3 downto 0)="0101" ?< ufixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c80_u := c80_a ?< c80_b;
    chku(c80_u, 'X', "case 80 ufixed Z in right ?<");
    -- case 81: ufixed(3 downto 0)="0101" ?<= ufixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c81_u := c81_a ?<= c81_b;
    chku(c81_u, 'X', "case 81 ufixed Z in right ?<=");
    -- case 82: ufixed(3 downto 0)="0101" ?> ufixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c82_u := c82_a ?> c82_b;
    chku(c82_u, 'X', "case 82 ufixed Z in right ?>");
    -- case 83: ufixed(3 downto 0)="0101" ?>= ufixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c83_u := c83_a ?>= c83_b;
    chku(c83_u, 'X', "case 83 ufixed Z in right ?>=");
    -- case 84: ufixed(3 downto 0)="U101" ?< ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c84_u := c84_a ?< c84_b;
    chku(c84_u, 'X', "case 84 ufixed U in left ?<");
    -- case 85: ufixed(3 downto 0)="U101" ?<= ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c85_u := c85_a ?<= c85_b;
    chku(c85_u, 'X', "case 85 ufixed U in left ?<=");
    -- case 86: ufixed(3 downto 0)="U101" ?> ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c86_u := c86_a ?> c86_b;
    chku(c86_u, 'X', "case 86 ufixed U in left ?>");
    -- case 87: ufixed(3 downto 0)="U101" ?>= ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c87_u := c87_a ?>= c87_b;
    chku(c87_u, 'X', "case 87 ufixed U in left ?>=");
    -- case 88: ufixed(3 downto 0)="01-1" ?> ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; '-' in a compare string reports an error and returns X (numeric_std-body :2232-2243); body severity error
    c88_u := c88_a ?> c88_b;
    chku(c88_u, 'X', "case 88 ufixed dash operand ?>");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
