-- fsim: top=k3_block_port_group_record(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 11.2, 6.5.7.1, 6.5.2: a block's mode-view port associated
-- element by element. Each formal part `l.e` selects the element of the
-- port's record type whose identifier is e (8.3, 15.4: any letter case),
-- in whatever order the port map lists them; a further selector selects
-- into an element with a record view of its own. Each actual is the signal
-- its name denotes.
package k3_block_port_group_record_pack is
  type lane_t is record
    valid : bit;
    data  : bit_vector(3 downto 0);
    ready : bit;
  end record;
  type pair_t is record
    ack : bit;
    one : lane_t;
  end record;
  view producer of lane_t is
    ready : in;
    data, valid : out;
  end view;
  view pair_v of pair_t is
    ack : in;
    one : view producer;
  end view;
end package;

use work.k3_block_port_group_record_pack.all;
entity k3_block_port_group_record is
end entity;

architecture a of k3_block_port_group_record is
  signal v, r : bit;
  signal d : bit_vector(3 downto 0);
  signal ack, one_valid, one_ready : bit;
  signal one_data : bit_vector(3 downto 0);
begin
  flat : block
    port (l : view producer);
    port map (l.READY => r, l.Data => d, l.valid => v);
  begin
    l.valid <= l.ready;
    l.data <= "1010";
  end block;

  nested : block
    port (p : view pair_v);
    port map (p.one.Ready => one_ready, p.ACK => ack, p.one.data => one_data,
              p.One.valid => one_valid);
  begin
    p.one.valid <= p.ack;
    p.one.data <= "0110" when p.one.ready = '1' else "0000";
  end block;

  process
  begin
    r <= '1';
    ack <= '1';
    one_ready <= '1';
    wait for 1 ns;
    assert v = '1' report "flat valid" severity failure;
    assert d = "1010" report "flat data" severity failure;
    assert one_valid = '1' report "nested valid" severity failure;
    assert one_data = "0110" report "nested data" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
