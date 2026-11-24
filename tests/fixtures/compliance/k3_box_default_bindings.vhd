-- fsim: top=k3_box_default_bindings_cfg std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.6.2: a formal generic subprogram with a box default
-- (`is <>`) left unassociated denotes the subprogram with the same designator
-- and a conforming profile directly visible at the place of the generic
-- association list. Each instance below reaches the entity's formal F in a
-- different way:
--   direct        entity instantiation (11.7.1), map written at the instance;
--   by_default    component instantiation, the component's local F a box
--                 default decided at the instance, the entity's F associated
--                 with the local F by the default binding (7.3.3);
--   by_cfg        the same component configured by the configuration
--                 declaration (7.3.2.2: its binding indication has no generic
--                 map, so the default generic map aspect is assumed, 7.3.3);
--   by_cfg_unit   a `configuration` instantiation (11.7.1): its map
--                 associates the formals of the configuration's entity.
-- Every instance is in block B, whose own F (x + 70) hides the architecture's
-- F (x + 10) there (12.3: a homograph in an inner region hides the outer
-- one), so each F(1) is 71.
package k3_box_pkg is
  type word is range 0 to 1000;
end package;

use work.k3_box_pkg.all;
entity k3_box_child is
  generic (function f (x : word) return word is <>);
  port (o : out word);
end entity;

architecture a of k3_box_child is
begin
  o <= f(1);
end architecture;

configuration k3_box_child_cfg of k3_box_child is
  for a
  end for;
end configuration;

use work.k3_box_pkg.all;
entity k3_box_default_bindings is
end entity;

architecture t of k3_box_default_bindings is
  function f (x : word) return word is
  begin
    return x + 10;
  end function;
  component k3_box_child is
    generic (function f (x : word) return word is <>);
    port (o : out word);
  end component;
  signal s_direct, s_default, s_cfg, s_cfg_unit : word;
begin
  b : block
    function f (x : word) return word is
    begin
      return x + 70;
    end function;
  begin
    direct : entity work.k3_box_child(a) port map (o => s_direct);
    by_default : k3_box_child port map (o => s_default);
    by_cfg : k3_box_child port map (o => s_cfg);
    by_cfg_unit : configuration work.k3_box_child_cfg port map (o => s_cfg_unit);
  end block;

  process
  begin
    wait for 1 ns;
    assert s_direct = 71 report "direct: " & word'image(s_direct) severity failure;
    assert s_default = 71 report "by_default: " & word'image(s_default) severity failure;
    assert s_cfg = 71 report "by_cfg: " & word'image(s_cfg) severity failure;
    assert s_cfg_unit = 71 report "by_cfg_unit: " & word'image(s_cfg_unit) severity failure;
    if s_direct = 71 and s_default = 71 and s_cfg = 71 and s_cfg_unit = 71 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

configuration k3_box_default_bindings_cfg of k3_box_default_bindings is
  for t
    for b
      for by_cfg : k3_box_child
        use entity work.k3_box_child(a);
      end for;
    end for;
  end for;
end configuration;
