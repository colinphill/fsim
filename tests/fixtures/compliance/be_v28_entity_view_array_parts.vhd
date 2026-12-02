-- fsim: top=be_v28_entity_view_array_parts(t) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.2, 6.5.6.3, 6.5.7.1: an entity's mode-view port of an
-- unconstrained array of records whose element `data` is unconstrained,
-- associated element by element, takes the element's constraint and its
-- index range from its actuals, both (gate BE R4 V28). Vivado xsim
-- 2025.2.1 prints PASS.
package be_v28_entity_view_array_parts_pkg is
  type axis_t is record data : bit_vector; end record;
  type axis_arr_t is array (natural range <>) of axis_t;
  view s_axis_v of axis_t is
    data : out;
  end view;
end package;
use work.be_v28_entity_view_array_parts_pkg.all;
entity be_v28_entity_view_array_parts_c is
  port (s_axis : view (s_axis_v) of axis_arr_t);
end entity;
architecture a of be_v28_entity_view_array_parts_c is
begin
  process begin
    assert s_axis'length = 2 and s_axis(1).data'length = 2
      report "lengths" severity failure;
    s_axis(1).data <= "10";
    s_axis(0).data <= "01";
    wait;
  end process;
end architecture;
use work.be_v28_entity_view_array_parts_pkg.all;
entity be_v28_entity_view_array_parts is end entity;
architecture t of be_v28_entity_view_array_parts is
  signal s : axis_arr_t(0 to 1)(data(1 downto 0));
begin
  u : entity work.be_v28_entity_view_array_parts_c
    port map (s_axis(0) => s(0), s_axis(1) => s(1));
  process begin
    wait for 1 ns;
    assert s(1).data = "10" and s(0).data = "01" report "s" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
