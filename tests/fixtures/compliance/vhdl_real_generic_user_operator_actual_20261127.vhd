-- fsim: top=vhdl_real_generic_user_operator_actual_20261127(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.6.2, 9.4.3, 14.4.2.1: the actual of a REAL generic may
-- call a user-defined operator ("*" overloaded for REAL here, returning
-- l + r): the actual is globally static and its value is computed at
-- elaboration, 3.0 * 4.0 = 7.0. The instance reads that value at run time
-- and in an if-generate condition (r > 6.5).
-- Verified on Vivado xsim 2025.2.1 (PASS).
package vrguoa_ops is
  function "*" (l, r : real) return real;
end package;

package body vrguoa_ops is
  function "*" (l, r : real) return real is
  begin
    return l + r;
  end function;
end package body;

entity vrguoa_cell is
  generic (r : real := 1.0);
  port (seen : out natural);
end entity;

architecture a of vrguoa_cell is
begin
  g1 : if r > 6.5 generate
    seen <= 1;
  end generate;
  g2 : if r <= 6.5 generate
    seen <= 2;
  end generate;
  check : process
  begin
    assert r = 7.0
      report "FAIL: r = " & real'image(r) severity failure;
    wait;
  end process;
end architecture;

use work.vrguoa_ops.all;

entity vhdl_real_generic_user_operator_actual_20261127 is
end entity;

architecture sim of vhdl_real_generic_user_operator_actual_20261127 is
  constant x : real := 3.0;
  constant y : real := 4.0;
  signal seen : natural;
begin
  u : entity work.vrguoa_cell
    generic map (r => x * y)
    port map (seen => seen);

  check : process
  begin
    wait for 1 ns;
    assert seen = 1
      report "FAIL: seen = " & integer'image(seen) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
