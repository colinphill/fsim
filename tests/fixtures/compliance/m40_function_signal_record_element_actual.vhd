-- fsim: top=m40_function_signal_record_element_actual(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A selected name of a record element of a signal (`r.clk`, IEEE
-- 1076-2008 8.3) is a signal, so it is an actual for a formal signal
-- parameter of a function (4.2.2.2, 6.5.7.1); the function reads that
-- element's value, and 'EVENT of the formal is the element's event.
library ieee;
use ieee.std_logic_1164.all;
entity m40_function_signal_record_element_actual is end;
architecture a of m40_function_signal_record_element_actual is
  type rec_t is record
    d : integer;
    clk : std_logic;
  end record;
  signal r : rec_t := (5, '0');
  function hi(signal s : std_logic) return boolean is
  begin
    return s = '1';
  end function;
  function edge(signal s : std_logic) return boolean is
  begin
    return s'event and s = '1';
  end function;
  function val(signal s : integer) return integer is
  begin
    return s;
  end function;
begin
  process
    variable ok : boolean := true;
    variable saw_edge : boolean := false;
  begin
    if hi(r.clk) then
      ok := false;
      report "hi(r.clk) before the edge" severity warning;
    end if;
    r.clk <= '1' after 1 ns;
    r.d <= 9 after 1 ns;
    wait on r;
    saw_edge := edge(r.clk);
    if not hi(r.clk) or not saw_edge or val(r.d) /= 9 then
      ok := false;
      report "after the edge: hi=" & boolean'image(hi(r.clk)) & " edge="
        & boolean'image(saw_edge) & " d=" & integer'image(val(r.d))
        severity warning;
    end if;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end;
