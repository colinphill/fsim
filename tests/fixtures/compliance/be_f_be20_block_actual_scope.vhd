-- fsim: top=be_f_be20_block_actual_scope(t) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008/2019 11.2: the actuals of a block header's port map are
-- evaluated in the context of the enclosing declarative region; an actual of
-- the port map never denotes a formal port of the same block (11.2 NOTE 2).
-- `port map (p => p)` associates the block port p with the enclosing signal
-- p, for an unconstrained vector port and a mode-view port (gate BE R4 found
-- F-BE-20; nvc issue1366 shape). Vivado xsim 2025.2.1 prints PASS.
entity be_f_be20_block_actual_scope is end entity;
architecture t of be_f_be20_block_actual_scope is
  type axis_t is record data : bit_vector; end record;
  type axis_arr_t is array (natural range <>) of axis_t;
  view s_axis_v of axis_t is data : out; end view;
  signal p : bit_vector(0 to 1);
  signal s_axis : axis_arr_t(0 to 1)(data(1 downto 0));
begin
  b1 : block
    port (p : out bit_vector);
    port map (p => p);
  begin
    process begin
      assert p'length = 2 report "b1 length" severity failure;
      p <= "10";
      wait;
    end process;
  end block;
  b2 : block
    port (s_axis : view (s_axis_v) of axis_arr_t);
    port map (s_axis => s_axis);
  begin
    process begin
      assert s_axis(1).data'length = 2 report "b2 length" severity failure;
      s_axis(1).data <= "10";
      s_axis(0).data <= "01";
      wait;
    end process;
  end block;
  process begin
    wait for 1 ns;
    assert p = "10" report "p" severity failure;
    assert s_axis(1).data = "10" and s_axis(0).data = "01"
      report "s_axis" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
