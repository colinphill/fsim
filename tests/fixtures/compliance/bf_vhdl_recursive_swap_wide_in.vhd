-- fsim: top=bf_vhdl_recursive_swap_wide_in(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.1, 14.6: a recursive call that passes its own array
-- parameters in swapped order (`f(b, a)` inside f): every actual is the
-- value at the call, so the swap holds (audit r23 P1: both formals ended up
-- holding b); the integer form for comparison.
package bf_vhdl_recursive_swap_wide_in_pkg is
  type iv is array (0 to 9) of integer;
  function sum(a : iv) return integer;
  procedure rswap(a, b : in iv; n : natural; r : inout iv);
  function fsw(a, b : iv; n : natural) return integer;
  function fsn(a, b : integer; n : natural) return integer;
end package;

package body bf_vhdl_recursive_swap_wide_in_pkg is
  function sum(a : iv) return integer is
    variable s : integer := 0;
  begin
    for i in a'range loop s := s + a(i) * (i + 1); end loop;
    return s;
  end;
  procedure rswap(a, b : in iv; n : natural; r : inout iv) is
  begin
    if n = 0 then
      for i in r'range loop r(i) := a(i) - 2 * b(i); end loop;
    else
      rswap(b, a, n - 1, r);
    end if;
  end;
  function fsw(a, b : iv; n : natural) return integer is
  begin
    if n = 0 then return sum(a) - 3 * sum(b); end if;
    return fsw(b, a, n - 1);
  end;
  function fsn(a, b : integer; n : natural) return integer is
  begin
    if n = 0 then return a - 3 * b; end if;
    return fsn(b, a, n - 1);
  end;
end package body;

use work.bf_vhdl_recursive_swap_wide_in_pkg.all;

entity bf_vhdl_recursive_swap_wide_in is
end entity;

architecture sim of bf_vhdl_recursive_swap_wide_in is
begin
  process
    variable v : iv := (1, 2, 3, 4, 5, 6, 7, 8, 9, 10);
    variable w : iv := (others => 3);
    variable v2 : iv;
  begin
    rswap(v, w, 3, v2);
    assert sum(v2) = -605 report "rswap3 " & integer'image(sum(v2)) severity failure;
    rswap(v, w, 4, v2);
    assert sum(v2) = 55 report "rswap4 " & integer'image(sum(v2)) severity failure;
    assert fsw(v, w, 3) = -990 report "fsw3 " & integer'image(fsw(v, w, 3)) severity failure;
    assert fsw(v, w, 2) = -110 report "fsw2 " & integer'image(fsw(v, w, 2)) severity failure;
    assert fsn(5, 7, 3) = -8 and fsn(5, 7, 2) = -16 report "fsn" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
