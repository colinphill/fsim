-- fsim: top=m44_psl_typed_leaves(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1850-2010 5.1.2, 5.2.3 (IEEE 1076-2019 9.2.9, 12.5): each maximal
-- HDL Boolean of a PSL property is a VHDL condition of the unit, typed like
-- any expression: overload resolution picks the visible "=" (a user "=" of
-- a user type too), std_ulogic "=" is the predefined enumeration equality
-- ('X' = 'X' is TRUE, 'H' = '1' is FALSE), integers, vectors and function
-- calls have their VHDL values. prev(e) is the value of e at the previous
-- tick of the directive's clock, its initial value before the first one
-- (5.2.3.1); stable(e) is prev(e) = e, rose(e) and fell(e) compare prev(e)
-- and e with '0' and '1' (5.2.3.3-5.2.3.5). countones() counts the bits
-- that are '1', onehot() needs exactly one, isunknown() is TRUE when a bit
-- is neither '0' nor '1' ('H' is an unknown value, 1850 3.1) (5.2.3.7,
-- 5.2.3.8, 5.2.3.11). A failing directive with a report clause shows its
-- String, a VHDL STRING expression evaluated at the failing tick, as the
-- whole message at severity error (1850 7.1.1). The leaf values at each
-- tick were checked on Vivado xsim 2025.2.1 with the equivalent clocked
-- VHDL assertions (xsim has no VHDL PSL).
library ieee;
use ieee.std_logic_1164.all;

package m44_psl_typed_leaves_pkg is
  type level is (low, mid, high);
  -- Two levels are equal when both are high or neither is.
  function "=" (l, r : level) return boolean;
end package;

package body m44_psl_typed_leaves_pkg is
  function "=" (l, r : level) return boolean is
  begin
    return (level'pos(l) = 2) = (level'pos(r) = 2);
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.m44_psl_typed_leaves_pkg.all;

entity m44_psl_typed_leaves is
end entity;

architecture a of m44_psl_typed_leaves is
  signal clk : bit := '0';
  signal x, y : std_ulogic := 'X';
  signal h : std_ulogic := 'H';
  signal r : std_ulogic := '0';
  signal p, q : level := low;
  signal n : integer := 0;
  signal v : std_logic_vector(3 downto 0) := "1H01";
  signal w : std_logic_vector(3 downto 0) := "0100";

  function even(k : integer) return boolean is
  begin
    return k mod 2 = 0;
  end function;
  -- psl default clock is rising_edge(clk);
begin
  -- psl metavalue_equal : assert always (x = y);
  -- psl weak_high : assert always (h /= '1');
  -- psl user_equal : assert always (p = q);
  -- psl increment : assert always (n > 0 -> n = prev(n) + 1);
  -- psl changing : assert always (n > 0 -> not stable(n));
  -- psl constant_vector : assert always stable(v);
  -- psl vector_differs : assert always (v /= w);
  -- psl ones : assert always (countones(v) = 2);
  -- psl one_hot : assert always onehot(w);
  -- psl unknown_bits : assert always isunknown(v);
  -- psl known_bits : assert always not isunknown(w);
  -- psl rising : assert always (rose(r) -> n = 2);
  -- psl falling : assert always (fell(r) -> n = 3);
  -- psl limit : assert always (n < 2) report "limit n=" & to_string(n);
  -- psl call : assert always even(n) report "call n=" & to_string(n);
  process
  begin
    q <= mid;
    for i in 1 to 4 loop
      wait for 1 ns;
      clk <= '1';
      wait for 5 ns;
      clk <= '0';
      n <= n + 1;
      if i = 2 then
        r <= '1';
      elsif i = 3 then
        r <= '0';
      end if;
      wait for 4 ns;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;
