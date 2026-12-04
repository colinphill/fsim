-- fsim: top=be_r5_vhdl_numeric_match_order(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.8.5: NUMERIC_STD "?<", "?<=", "?>", "?>=" of UNSIGNED and
-- SIGNED operands of different lengths, and the mixed forms with an integer,
-- which the body converts by TO_UNSIGNED / TO_SIGNED (R, L'LENGTH) (C.57-C.60:
-- 17 truncates to "0001"); a metavalue gives 'X' (gate BE R5, next-gate-found
-- entry 114). Vivado xsim 2025.2.1 prints PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity be_r5_vhdl_numeric_match_order is end entity;
architecture a of be_r5_vhdl_numeric_match_order is
  signal lhs : signed(3 downto 0) := "1110";
  signal rhs : signed(3 downto 0) := "0001";
  signal less : std_ulogic;
begin
  less <= lhs ?< rhs;
  process
    variable s1 : signed(3 downto 0) := "1110";
    variable s2 : signed(5 downto 0) := "000001";
    variable u1 : unsigned(3 downto 0) := "1110";
    variable u2 : unsigned(3 downto 0) := "0001";
    variable ux : unsigned(3 downto 0) := "1X01";
  begin
    wait for 1 ns;
    assert less = '1' report "signal ?<" severity failure;
    assert (s1 ?< s2) = '1' and (s1 ?>= s2) = '0' report "signed" severity failure;
    assert (u1 ?<= u2) = '0' and (u1 ?> u2) = '1' report "unsigned" severity failure;
    assert (s1 ?< 3) = '1' report "signed integer" severity failure;
    assert (u2 ?< 17) = '0' report "unsigned natural truncated" severity failure;
    assert (ux ?< u2) = 'X' report "metavalue" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
