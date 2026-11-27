-- fsim: top=k4_box_default_alias(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.6.3, 6.5.6.2, 6.5.7.2: an alias of a subprogram denotes
-- that subprogram. The architecture's alias F of K4_BOX_ALIAS_PKG.G is the
-- one declaration with the designator F directly visible at each generic
-- association list below, and it conforms to the formal F, so:
--   u_box    F `is <>` unassociated denotes G (the subprogram the alias
--            denotes);
--   u_named  F associated with the alias name F denotes G as well.
package k4_box_alias_pkg is
  function g (x : integer) return integer;
end package;

package body k4_box_alias_pkg is
  function g (x : integer) return integer is
  begin
    return x + 50;
  end function;
end package body;

entity k4_box_alias_child is
  generic (function f (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture rtl of k4_box_alias_child is
begin
  o <= f(1);
end architecture;

entity k4_box_default_alias is
end entity;

architecture a of k4_box_default_alias is
  alias f is work.k4_box_alias_pkg.g [integer return integer];
  signal s_box, s_named : integer := 0;
begin
  u_box : entity work.k4_box_alias_child port map (o => s_box);
  u_named : entity work.k4_box_alias_child generic map (f => f) port map (o => s_named);

  -- Each check stops the run with severity failure when it fails.
  check : process
  begin
    wait for 1 ns;
    assert s_box = 51 report "alias box default: " & integer'image(s_box) severity failure;
    assert s_named = 51 report "alias named actual: " & integer'image(s_named)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
