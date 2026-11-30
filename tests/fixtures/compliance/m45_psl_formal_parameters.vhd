-- fsim: top=m45_psl_formal_parameters(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Formal parameters of PSL declarations (IEEE 1850-2010 6.5, Syntax 6-57): `boolean a, b`
-- declares two Boolean formals and `;` separates `const n`, a statically
-- computable Numeric (6.5.1). A const formal may be a temporal bound
-- ({a[*n]}), the actual of another instance (handshake(a, b, n)) and an
-- operand of an HDL expression (level <= n) (6.5.1.1; F-K-V168, F-K-V169).
-- A name the body applies to a formal is a declaration of the region
-- (is_high(a), 12.3; F-K-V167); prev(a) and rose(a) are the built-ins
-- (5.2.3). Every assertion holds: req is high for one cycle and ack the
-- cycle after it, and level never exceeds 3, so a failing assertion's
-- report fails the test. Vivado xsim 2025.2.1 does not evaluate PSL
-- comments; the values are from 1850.
library ieee;
use ieee.std_logic_1164.all;

entity m45_psl_formal_parameters is
end entity;

architecture test of m45_psl_formal_parameters is
  signal clk : std_logic := '0';
  signal req, ack : std_logic := '0';
  signal level : integer range 0 to 7 := 0;

  function is_high(v : std_logic) return boolean is
  begin
    return v = '1';
  end function;

  -- psl default clock is rising_edge(clk);
  -- psl sequence handshake(boolean a, b; const n) is {a[*n] ; b};
  -- psl property responds(boolean a, b; const n) is always ({a} |-> {handshake(a, b, n)});
  -- psl property follows(boolean a, b) is always ({is_high(a)} |=> {is_high(b)});
  -- psl property bounded(const n) is always (level <= n);
  -- psl property rises(boolean a) is always (rose(a) -> prev(a) = '0');
begin
  clk <= not clk after 5 ns when now < 300 ns;

  -- psl A_FOLLOWS: assert follows(req, ack);
  -- psl A_BOUNDED: assert bounded(3);
  -- psl A_RISES: assert rises(req);
  -- psl A_RESPONDS: assert responds(req, ack, 1);

  process
  begin
    for k in 1 to 3 loop
      wait until falling_edge(clk);
      req <= '1';
      level <= k;
      wait until falling_edge(clk);
      req <= '0';
      ack <= '1';
      wait until falling_edge(clk);
      ack <= '0';
    end loop;
    wait for 50 ns;
    report "PASS";
    wait;
  end process;
end architecture;
