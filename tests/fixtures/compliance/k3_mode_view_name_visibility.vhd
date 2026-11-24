-- fsim: top=k3_mode_view_name_visibility_tb(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.2, 12.3, 12.4, 13.4: the mode view name of a
-- view-based interface denotes the mode view visible at the interface. An
-- architecture's component sees the views its entity's use clause makes
-- visible (the context clause of the primary unit applies to the secondary
-- unit), and a mode view declared in the architecture hides a homograph a
-- use clause makes potentially visible there.
package k3_mode_view_name_visibility_pack is
  type lane_t is record
    valid : bit;
    ready : bit;
  end record;
  view producer of lane_t is
    valid : out;
    ready : in;
  end view;
end package;

use work.k3_mode_view_name_visibility_pack.all;
entity k3_mode_view_name_visibility_sub is
  port (b : view producer);
end entity;

architecture a of k3_mode_view_name_visibility_sub is
begin
  b.valid <= b.ready;
end architecture;

use work.k3_mode_view_name_visibility_pack.all;
entity k3_mode_view_name_visibility_tb is
end entity;

architecture a of k3_mode_view_name_visibility_tb is
  -- PRODUCER through the entity's use clause.
  component k3_mode_view_name_visibility_sub is
    port (b : view producer);
  end component;
  signal s : lane_t;
begin
  u : component k3_mode_view_name_visibility_sub port map (b => s);

  local : block
    -- A mode view PRODUCER declared here hides the package's (12.4).
    type local_lane_t is record
      ready : bit;
      valid : bit;
    end record;
    view producer of local_lane_t is
      ready : out;
      valid : in;
    end view;
    component k3_mode_view_name_visibility_local is
      port (b : view producer);
    end component;
  begin
  end block;

  process
  begin
    s.ready <= '1';
    wait for 1 ns;
    assert s.valid = '1' severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
