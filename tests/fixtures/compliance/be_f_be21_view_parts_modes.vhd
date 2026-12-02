-- fsim: top=be_f_be21_view_parts_modes(t) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.2, 6.5.7.1: a mode-view port associated part by part
-- drives only the actuals of its out, inout and buffer elements; the
-- actual of an in element keeps its own sources (here the testbench's
-- '1'). u: an entity's record view, its parts listed out of declaration
-- order; b1 and u2: a block's and an entity's array view whose element
-- view has an in and an out element, associated element by element (gate
-- BE R4 F-BE-21). Vivado xsim 2025.2.1 prints PASS.
package be_f_be21_view_parts_modes_pkg is
  type lane_t is record
    valid : bit;
    data  : bit_vector(3 downto 0);
    ready : bit;
  end record;
  view producer of lane_t is
    ready : in;
    data, valid : out;
  end view;
  type hs_t is record
    valid : bit;
    ready : bit;
  end record;
  type hs_arr_t is array (natural range <>) of hs_t;
  view hs_producer of hs_t is
    valid : out;
    ready : in;
  end view;
end package;
use work.be_f_be21_view_parts_modes_pkg.all;
entity be_f_be21_view_parts_modes_c is
  port (l : view producer);
end entity;
architecture a of be_f_be21_view_parts_modes_c is
begin
  l.valid <= l.ready;
  l.data <= "1010";
end architecture;
use work.be_f_be21_view_parts_modes_pkg.all;
entity be_f_be21_view_parts_modes_a is
  port (p : view (hs_producer) of hs_arr_t);
end entity;
architecture a of be_f_be21_view_parts_modes_a is
begin
  p(0).valid <= p(0).ready;
  p(1).valid <= not p(1).ready;
end architecture;
use work.be_f_be21_view_parts_modes_pkg.all;
entity be_f_be21_view_parts_modes is end entity;
architecture t of be_f_be21_view_parts_modes is
  signal v, r : bit;
  signal d : bit_vector(3 downto 0);
  signal s, e : hs_arr_t(0 to 1);
begin
  u : entity work.be_f_be21_view_parts_modes_c
    port map (l.READY => r, l.Data => d, l.valid => v);
  b1 : block
    port (p : view (hs_producer) of hs_arr_t);
    port map (p(0) => s(1), p(1) => s(0));
  begin
    p(0).valid <= p(0).ready;
    p(1).valid <= not p(1).ready;
  end block;
  u2 : entity work.be_f_be21_view_parts_modes_a
    port map (p(0) => e(0), p(1) => e(1));
  process begin
    r <= '1';
    s(0).ready <= '1';
    s(1).ready <= '1';
    e(0).ready <= '1';
    e(1).ready <= '0';
    wait for 1 ns;
    assert r = '1' and v = '1' and d = "1010" report "u" severity failure;
    assert s(0).ready = '1' and s(1).ready = '1' report "b1 ready"
      severity failure;
    assert s(1).valid = '1' and s(0).valid = '0' report "b1 valid"
      severity failure;
    assert e(0).ready = '1' and e(1).ready = '0' report "u2 ready"
      severity failure;
    assert e(0).valid = '1' and e(1).valid = '1' report "u2 valid"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
