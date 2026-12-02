-- fsim: top=be_v28_block_view_array_parts(t) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.2, 6.5.6.3, 6.5.7.1, 11.2: a block's mode-view port of
-- an unconstrained array of records whose element `data` is unconstrained,
-- associated element by element, takes its index range and the element's
-- constraint from its actuals, which are evaluated in the enclosing region
-- (`s_axis(0) => s_axis(0)` names the architecture's signal, never the
-- port); the block's port map binds by the rules of an instance's (gate BE
-- R4 V28, nvc issue1366). b1 uses the formal's own name for the actual, b2
-- another signal. Vivado xsim 2025.2.1 prints PASS.
entity be_v28_block_view_array_parts is end entity;
architecture t of be_v28_block_view_array_parts is
  type axis_t is record data : bit_vector; end record;
  type axis_arr_t is array (natural range <>) of axis_t;
  view s_axis_v of axis_t is
    data : out;
  end view;
  signal s_axis : axis_arr_t(0 to 1)(data(1 downto 0));
  signal t_axis : axis_arr_t(0 to 1)(data(2 downto 0));
begin
  b1 : block
    port (s_axis : view (s_axis_v) of axis_arr_t);
    port map (s_axis(0) => s_axis(0), s_axis(1) => s_axis(1));
  begin
    process begin
      assert s_axis'length = 2 and s_axis(1).data'length = 2
        report "b1 lengths" severity failure;
      s_axis(1).data <= "10";
      s_axis(0).data <= "01";
      wait;
    end process;
  end block;
  b2 : block
    port (p : view (s_axis_v) of axis_arr_t);
    port map (p(0) => t_axis(1), p(1) => t_axis(0));
  begin
    process begin
      assert p'length = 2 and p(0).data'length = 3
        report "b2 lengths" severity failure;
      p(0).data <= "110";
      p(1).data <= "011";
      wait;
    end process;
  end block;
  process begin
    wait for 1 ns;
    assert s_axis(1).data = "10" and s_axis(0).data = "01"
      report "s_axis" severity failure;
    assert t_axis(1).data = "110" and t_axis(0).data = "011"
      report "t_axis" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
