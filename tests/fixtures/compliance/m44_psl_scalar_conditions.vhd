-- fsim: top=m44_psl_scalar_conditions(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1850-2010 5.1.2 (IEEE 1076-2019 9.2.9, 12.5): a PSL Boolean on
-- scalar signals is a VHDL condition typed like any expression. The
-- predefined std_ulogic "=" is the enumeration equality, so 'X' = 'X' is
-- TRUE and 'H' = '1' is FALSE; a visible user "=" of a user type is the
-- one overload resolution picks. Every directive here holds. The values
-- were checked on Vivado xsim 2025.2.1 with the equivalent clocked VHDL
-- assertions (xsim has no VHDL PSL).
library ieee;
use ieee.std_logic_1164.all;

package m44_psl_scalar_conditions_pkg is
  type level is (low, mid, high);
  -- Two levels are equal when both are high or neither is.
  function "=" (l, r : level) return boolean;
end package;

package body m44_psl_scalar_conditions_pkg is
  function "=" (l, r : level) return boolean is
  begin
    return (level'pos(l) = 2) = (level'pos(r) = 2);
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.m44_psl_scalar_conditions_pkg.all;

entity m44_psl_scalar_conditions is
end entity;

architecture a of m44_psl_scalar_conditions is
  signal clk : bit := '0';
  signal x, y : std_ulogic := 'X';
  signal h : std_ulogic := 'H';
  signal p, q : level := low;
  -- psl default clock is rising_edge(clk);
begin
  -- psl metavalue_equal : assert always (x = y);
  -- psl weak_high : assert always not (h = '1');
  -- psl user_equal : assert always (p = q);
  process
  begin
    q <= mid;
    for i in 1 to 3 loop
      wait for 1 ns;
      clk <= '1';
      wait for 5 ns;
      clk <= '0';
      wait for 4 ns;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;
