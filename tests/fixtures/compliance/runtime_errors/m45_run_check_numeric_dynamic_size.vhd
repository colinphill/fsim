-- fsim-expect-run: top=m45_run_check_numeric_dynamic_size std=2008
-- fsim-expect-text: m45_run_check_numeric_dynamic_size.vhd:25:5: fatal[FSIM-RUN-CHECK]: VHDL array length 8 does not match its target's length; process 'm45_run_check_numeric_dynamic_size.p'
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.8.5.3, 10.6.2.1: RESIZE (A8, FIVE + 3) has 8 elements
-- and the target u4 has 4, an error when the assignment executes; the
-- size comes from a signal, so it is known only then (F-K-V179). The
-- check names the assignment (F-K-V178). Vivado xsim 2025.2.1 (xelab
-- --rangecheck) reports the mismatch at run time.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m45_run_check_numeric_dynamic_size is
end entity;

architecture a of m45_run_check_numeric_dynamic_size is
  signal five : integer := 0;
begin
  five <= 5 after 1 ns;
  p : process
    variable a8 : unsigned(7 downto 0) := x"A5";
    variable u4 : unsigned(3 downto 0);
  begin
    wait for 2 ns;
    u4 := resize(a8, five + 3);
    report "PASS";
    wait;
  end process;
end architecture a;
