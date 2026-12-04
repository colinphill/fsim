-- fsim-expect: FSIM-ELAB-VHVIEW-007 top=be_r5_vhdl_view_dynamic_index_input_element std=2019
-- fsim-expect-text: is read-only within instance
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 8.1, 10.5.2.2, 6.5.2: the driver of `p(sel).g <= ...` with
-- a variable index covers every scalar subelement of the target's longest
-- static prefix, all of p, so the process drives the elements f, whose mode
-- in the mode view is in. A static index (`p(0).g`) drives only that
-- element and is legal. nvc 1.23.1 rejects the design ("element F of signal
-- P has multiple sources"; nvc regress driver22). Gate BE R5: fsim ran it.
entity be_r5_vhdl_view_dynamic_index_input_element is
end entity;

architecture test of be_r5_vhdl_view_dynamic_index_input_element is
  type t_rec is record
    f, g : integer;
  end record;
  type t_rec_array is array (natural range <>) of t_rec;
  view t_rec_in of t_rec is
    f : in;
    g : out;
  end view;
  signal s : t_rec;
begin
  b : block is
    port (p : view (t_rec_in) of t_rec_array);
    port map (p(0) => s);
  begin
    process (all) is
      variable sel : natural := 0;
    begin
      p(sel).g <= p(sel).f + 1;
    end process;
  end block;
end architecture;
