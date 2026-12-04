-- fsim: top=be_r5_vhdl_fixed_null_operations(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.4 (fixed_generic_pkg body), 5.3.2.2: the operations of
-- the fixed-point package whose body defines a null argument's result:
-- IS_X is FALSE, the reductions are their neutral elements ('1' for and,
-- '0' for or and xor), FIND_LEFTMOST and FIND_RIGHTMOST return ARG'LOW-1 and
-- ARG'HIGH+1, and STD_MATCH of arguments of different lengths is FALSE
-- (gate BE R5: the fixed lowering owns these natives). Vivado xsim 2025.2.1
-- and nvc 1.23.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity be_r5_vhdl_fixed_null_operations is
end entity;

architecture a of be_r5_vhdl_fixed_null_operations is
begin
  process
    variable n : ufixed(-1 downto 0);
    variable sn : sfixed(-1 downto 0);
    variable v : ufixed(3 downto 0) := "0101";
    variable ok : boolean := true;
  begin
    ok := ok and not is_x(n) and not is_x(sn);
    ok := ok and (and n) = '1' and (or sn) = '0' and (xor n) = '0';
    ok := ok and find_leftmost(n, '1') = -1 and find_rightmost(sn, '1') = 0;
    ok := ok and not std_match(n, v) and std_match(v, v);
    if ok then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;
