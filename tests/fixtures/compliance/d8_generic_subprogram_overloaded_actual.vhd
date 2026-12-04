-- fsim: top=d8_generic_subprogram_overloaded_actual(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.4, 6.5.7.2: the generic map of a subprogram instantiation
-- associates `init` (of the generic type T) with a call of an overloaded
-- function; `init'subtype` (16.2.2) then has the bounds of that value, and
-- `sum` is called without actuals (9.3.4). nvc 1.23.1 PASS; Vivado xsim
-- 2025.2.1 does not simulate subprogram instantiations (XSIM 43-4187).
library ieee;
use ieee.numeric_std.all;

entity d8_generic_subprogram_overloaded_actual is
end entity;

architecture test of d8_generic_subprogram_overloaded_actual is
  function generic_sum
    generic (
      type t;
      init : t;
      function "+" (l : t; r : integer) return t is <>)
    return t
  is
    variable rv : init'subtype := init;
  begin
    for i in 1 to 3 loop
      rv := rv + 1;
    end loop;
    return rv;
  end function;

  function sum is new generic_sum generic map (
    t => ieee.numeric_std.unsigned,
    init => ieee.numeric_std.to_unsigned(0, 4));
begin
  process
    variable us : unsigned(3 downto 0);
  begin
    us := sum;
    assert us = to_unsigned(3, 4) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
