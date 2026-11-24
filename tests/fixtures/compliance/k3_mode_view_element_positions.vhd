-- fsim: top=k3_mode_view_element_positions_tb(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.2: each element designator of a mode view denotes an
-- element of the view's record type, by that type (an element simple name,
-- 15.4: any letter case), in whatever order the view lists them. Nested
-- record and array element views apply to the elements they name.
package k3_mode_view_element_positions_pack is
  type lane_t is record
    Valid : bit;
    data  : bit_vector(3 downto 0);
    ready : bit;
  end record;
  type lanes_t is array (0 to 1) of lane_t;
  type bus_t is record
    lanes : lanes_t;
    one   : lane_t;
    ack   : bit;
  end record;
  view producer of lane_t is
    ready : in;
    DATA, valid : out;
  end view;
  view bus_v of bus_t is
    ack : in;
    one : view producer;
    lanes : view (producer);
  end view;
end package;

use work.k3_mode_view_element_positions_pack.all;
entity k3_mode_view_element_positions_sub is
  port (b : view bus_v);
end entity;

architecture a of k3_mode_view_element_positions_sub is
begin
  b.one.valid <= b.ack;
  b.one.data <= "1010" when b.one.ready = '1' else "0000";
  b.lanes(0).data <= "0011";
  b.lanes(1).valid <= '1';
end architecture;

use work.k3_mode_view_element_positions_pack.all;
entity k3_mode_view_element_positions_tb is
end entity;

architecture a of k3_mode_view_element_positions_tb is
  signal s : bus_t;
begin
  u : entity work.k3_mode_view_element_positions_sub port map (b => s);

  process
  begin
    s.ack <= '1';
    s.one.ready <= '1';
    wait for 1 ns;
    assert s.one.valid = '1' severity failure;
    assert s.one.data = "1010" severity failure;
    assert s.lanes(0).data = "0011" severity failure;
    assert s.lanes(1).valid = '1' severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
