-- fsim: top=e2_audit_fixed_misc_16(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: the matching ordering operators ?< ?<= ?> ?>=
-- (body :1830-1912, :1956-2038) with the numeric_std ordering. Expected values are derived from the cited text,
-- sfixed operands only. never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_16 is
end entity;

architecture audit of e2_audit_fixed_misc_16 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c89_a : sfixed(3 downto -2) := "011010";
    constant c89_b : sfixed(1 downto -1) := "011";
    variable c89_u : std_ulogic;
    constant c90_a : sfixed(3 downto -2) := "011010";
    constant c90_b : sfixed(1 downto -1) := "011";
    variable c90_u : std_ulogic;
    constant c91_a : sfixed(3 downto -2) := "011010";
    constant c91_b : sfixed(1 downto -1) := "011";
    variable c91_u : std_ulogic;
    constant c92_a : sfixed(3 downto -2) := "011010";
    constant c92_b : sfixed(1 downto -1) := "011";
    variable c92_u : std_ulogic;
    constant c93_a : sfixed(3 downto -2) := "000110";
    constant c93_b : sfixed(0 downto -1) := "01";
    variable c93_u : std_ulogic;
    constant c94_a : sfixed(3 downto -2) := "000110";
    constant c94_b : sfixed(0 downto -1) := "01";
    variable c94_u : std_ulogic;
    constant c95_a : sfixed(3 downto -2) := "000110";
    constant c95_b : sfixed(0 downto -1) := "01";
    variable c95_u : std_ulogic;
    constant c96_a : sfixed(3 downto -2) := "000110";
    constant c96_b : sfixed(0 downto -1) := "01";
    variable c96_u : std_ulogic;
    constant c97_a : sfixed(3 downto 0) := "1000";
    constant c97_b : sfixed(3 downto 0) := "0111";
    variable c97_u : std_ulogic;
    constant c98_a : sfixed(3 downto 0) := "1000";
    constant c98_b : sfixed(3 downto 0) := "0111";
    variable c98_u : std_ulogic;
    constant c99_a : sfixed(3 downto 0) := "1000";
    constant c99_b : sfixed(3 downto 0) := "0111";
    variable c99_u : std_ulogic;
    constant c100_a : sfixed(3 downto 0) := "1000";
    constant c100_b : sfixed(3 downto 0) := "0111";
    variable c100_u : std_ulogic;
    constant c101_a : sfixed(-1 downto -3) := "101";
    constant c101_b : sfixed(-2 downto -4) := "101";
    variable c101_u : std_ulogic;
    constant c102_a : sfixed(-1 downto -3) := "101";
    constant c102_b : sfixed(-2 downto -4) := "101";
    variable c102_u : std_ulogic;
    constant c103_a : sfixed(-1 downto -3) := "101";
    constant c103_b : sfixed(-2 downto -4) := "101";
    variable c103_u : std_ulogic;
    constant c104_a : sfixed(-1 downto -3) := "101";
    constant c104_b : sfixed(-2 downto -4) := "101";
    variable c104_u : std_ulogic;
    constant c105_a : sfixed(3 downto 0) := "01X1";
    constant c105_b : sfixed(3 downto 0) := "0101";
    variable c105_u : std_ulogic;
    constant c106_a : sfixed(3 downto 0) := "01X1";
    constant c106_b : sfixed(3 downto 0) := "0101";
    variable c106_u : std_ulogic;
    constant c107_a : sfixed(3 downto 0) := "01X1";
    constant c107_b : sfixed(3 downto 0) := "0101";
    variable c107_u : std_ulogic;
    constant c108_a : sfixed(3 downto 0) := "01X1";
    constant c108_b : sfixed(3 downto 0) := "0101";
    variable c108_u : std_ulogic;
    constant c109_a : sfixed(3 downto 0) := "0101";
    constant c109_b : sfixed(3 downto 0) := "01Z1";
    variable c109_u : std_ulogic;
    constant c110_a : sfixed(3 downto 0) := "0101";
    constant c110_b : sfixed(3 downto 0) := "01Z1";
    variable c110_u : std_ulogic;
    constant c111_a : sfixed(3 downto 0) := "0101";
    constant c111_b : sfixed(3 downto 0) := "01Z1";
    variable c111_u : std_ulogic;
    constant c112_a : sfixed(3 downto 0) := "0101";
    constant c112_b : sfixed(3 downto 0) := "01Z1";
    variable c112_u : std_ulogic;
    constant c113_a : sfixed(3 downto 0) := "U101";
    constant c113_b : sfixed(3 downto 0) := "0101";
    variable c113_u : std_ulogic;
    constant c114_a : sfixed(3 downto 0) := "U101";
    constant c114_b : sfixed(3 downto 0) := "0101";
    variable c114_u : std_ulogic;
    constant c115_a : sfixed(3 downto 0) := "U101";
    constant c115_b : sfixed(3 downto 0) := "0101";
    variable c115_u : std_ulogic;
    constant c116_a : sfixed(3 downto 0) := "U101";
    constant c116_b : sfixed(3 downto 0) := "0101";
    variable c116_u : std_ulogic;
    constant c117_a : sfixed(3 downto 0) := "01-1";
    constant c117_b : sfixed(3 downto 0) := "0101";
    variable c117_u : std_ulogic;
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
    -- case 89: sfixed(3 downto -2)="011010" ?< sfixed(1 downto -1)="011" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3/2
    c89_u := c89_a ?< c89_b;
    chku(c89_u, '0', "case 89 sfixed first pair ?<");
    -- case 90: sfixed(3 downto -2)="011010" ?<= sfixed(1 downto -1)="011" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3/2
    c90_u := c90_a ?<= c90_b;
    chku(c90_u, '0', "case 90 sfixed first pair ?<=");
    -- case 91: sfixed(3 downto -2)="011010" ?> sfixed(1 downto -1)="011" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3/2
    c91_u := c91_a ?> c91_b;
    chku(c91_u, '1', "case 91 sfixed first pair ?>");
    -- case 92: sfixed(3 downto -2)="011010" ?>= sfixed(1 downto -1)="011" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3/2
    c92_u := c92_a ?>= c92_b;
    chku(c92_u, '1', "case 92 sfixed first pair ?>=");
    -- case 93: sfixed(3 downto -2)="000110" ?< sfixed(0 downto -1)="01" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 1/2
    c93_u := c93_a ?< c93_b;
    chku(c93_u, '0', "case 93 sfixed second pair ?<");
    -- case 94: sfixed(3 downto -2)="000110" ?<= sfixed(0 downto -1)="01" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 1/2
    c94_u := c94_a ?<= c94_b;
    chku(c94_u, '0', "case 94 sfixed second pair ?<=");
    -- case 95: sfixed(3 downto -2)="000110" ?> sfixed(0 downto -1)="01" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 1/2
    c95_u := c95_a ?> c95_b;
    chku(c95_u, '1', "case 95 sfixed second pair ?>");
    -- case 96: sfixed(3 downto -2)="000110" ?>= sfixed(0 downto -1)="01" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 1/2
    c96_u := c96_a ?>= c96_b;
    chku(c96_u, '1', "case 96 sfixed second pair ?>=");
    -- case 97: sfixed(3 downto 0)="1000" ?< sfixed(3 downto 0)="0111" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -8 and 7
    c97_u := c97_a ?< c97_b;
    chku(c97_u, '1', "case 97 sfixed high bit ?<");
    -- case 98: sfixed(3 downto 0)="1000" ?<= sfixed(3 downto 0)="0111" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -8 and 7
    c98_u := c98_a ?<= c98_b;
    chku(c98_u, '1', "case 98 sfixed high bit ?<=");
    -- case 99: sfixed(3 downto 0)="1000" ?> sfixed(3 downto 0)="0111" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -8 and 7
    c99_u := c99_a ?> c99_b;
    chku(c99_u, '0', "case 99 sfixed high bit ?>");
    -- case 100: sfixed(3 downto 0)="1000" ?>= sfixed(3 downto 0)="0111" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -8 and 7
    c100_u := c100_a ?>= c100_b;
    chku(c100_u, '0', "case 100 sfixed high bit ?>=");
    -- case 101: sfixed(-1 downto -3)="101" ?< sfixed(-2 downto -4)="101" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -3/8 and -3/16
    c101_u := c101_a ?< c101_b;
    chku(c101_u, '1', "case 101 sfixed negative index only ?<");
    -- case 102: sfixed(-1 downto -3)="101" ?<= sfixed(-2 downto -4)="101" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -3/8 and -3/16
    c102_u := c102_a ?<= c102_b;
    chku(c102_u, '1', "case 102 sfixed negative index only ?<=");
    -- case 103: sfixed(-1 downto -3)="101" ?> sfixed(-2 downto -4)="101" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -3/8 and -3/16
    c103_u := c103_a ?> c103_b;
    chku(c103_u, '0', "case 103 sfixed negative index only ?>");
    -- case 104: sfixed(-1 downto -3)="101" ?>= sfixed(-2 downto -4)="101" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -3/8 and -3/16
    c104_u := c104_a ?>= c104_b;
    chku(c104_u, '0', "case 104 sfixed negative index only ?>=");
    -- case 105: sfixed(3 downto 0)="01X1" ?< sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c105_u := c105_a ?< c105_b;
    chku(c105_u, 'X', "case 105 sfixed X in left ?<");
    -- case 106: sfixed(3 downto 0)="01X1" ?<= sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c106_u := c106_a ?<= c106_b;
    chku(c106_u, 'X', "case 106 sfixed X in left ?<=");
    -- case 107: sfixed(3 downto 0)="01X1" ?> sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c107_u := c107_a ?> c107_b;
    chku(c107_u, 'X', "case 107 sfixed X in left ?>");
    -- case 108: sfixed(3 downto 0)="01X1" ?>= sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c108_u := c108_a ?>= c108_b;
    chku(c108_u, 'X', "case 108 sfixed X in left ?>=");
    -- case 109: sfixed(3 downto 0)="0101" ?< sfixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c109_u := c109_a ?< c109_b;
    chku(c109_u, 'X', "case 109 sfixed Z in right ?<");
    -- case 110: sfixed(3 downto 0)="0101" ?<= sfixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c110_u := c110_a ?<= c110_b;
    chku(c110_u, 'X', "case 110 sfixed Z in right ?<=");
    -- case 111: sfixed(3 downto 0)="0101" ?> sfixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c111_u := c111_a ?> c111_b;
    chku(c111_u, 'X', "case 111 sfixed Z in right ?>");
    -- case 112: sfixed(3 downto 0)="0101" ?>= sfixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c112_u := c112_a ?>= c112_b;
    chku(c112_u, 'X', "case 112 sfixed Z in right ?>=");
    -- case 113: sfixed(3 downto 0)="U101" ?< sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c113_u := c113_a ?< c113_b;
    chku(c113_u, 'X', "case 113 sfixed U in left ?<");
    -- case 114: sfixed(3 downto 0)="U101" ?<= sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c114_u := c114_a ?<= c114_b;
    chku(c114_u, 'X', "case 114 sfixed U in left ?<=");
    -- case 115: sfixed(3 downto 0)="U101" ?> sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c115_u := c115_a ?> c115_b;
    chku(c115_u, 'X', "case 115 sfixed U in left ?>");
    -- case 116: sfixed(3 downto 0)="U101" ?>= sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c116_u := c116_a ?>= c116_b;
    chku(c116_u, 'X', "case 116 sfixed U in left ?>=");
    -- case 117: sfixed(3 downto 0)="01-1" ?> sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; '-' in a compare string reports an error and returns X (numeric_std-body :2232-2243); body severity error
    c117_u := c117_a ?> c117_b;
    chku(c117_u, 'X', "case 117 sfixed dash operand ?>");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
