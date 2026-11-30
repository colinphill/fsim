-- fsim: top=vhdl_record_element_collision_generics_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4.3, 8.3, 11.8: a generic of a record type with the
-- elements f and \F\ (f : integer, \F\ : a 5-element std_logic_vector);
-- the conditions of generate statements and a port's array bound select
-- each element by the identifier written. Two instances with swapped
-- truth values tell the elements apart. One assertion per form. Vivado
-- xsim 2025.2.1 passes every check.
library ieee;
use ieee.std_logic_1164.all;

package vhdl_record_element_collision_generics_pkg is
  type rec_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
  end record;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_generics_pkg.all;

entity vhdl_record_element_collision_generics_sub is
  generic (gr : rec_t);
  port (o_f, o_ff, o_w : out integer);
end entity;

architecture rtl of vhdl_record_element_collision_generics_sub is
  signal w : bit_vector(0 to gr.f);
begin
  a : if gr.f = 3 generate
    o_f <= 1;
  else generate
    o_f <= 0;
  end generate;
  b : if gr.\F\ = "10100" generate
    o_ff <= 1;
  else generate
    o_ff <= 0;
  end generate;
  o_w <= w'length;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_generics_pkg.all;

entity vhdl_record_element_collision_generics_20261128 is
end entity;

architecture sim of vhdl_record_element_collision_generics_20261128 is
  signal f1, ff1, w1, f2, ff2, w2 : integer;
begin
  u1 : entity work.vhdl_record_element_collision_generics_sub
    generic map (gr => (f => 3, \F\ => "00000"))
    port map (o_f => f1, o_ff => ff1, o_w => w1);
  u2 : entity work.vhdl_record_element_collision_generics_sub
    generic map (gr => (\F\ => "10100", f => 0))
    port map (o_f => f2, o_ff => ff2, o_w => w2);
  process
  begin
    wait for 1 ns;
    assert f1 = 1 report "FAIL: u1 generate gr.f" severity failure;
    assert ff1 = 0 report "FAIL: u1 generate gr.\F\" severity failure;
    assert w1 = 4 report "FAIL: u1 bound gr.f" severity failure;
    assert f2 = 0 report "FAIL: u2 generate gr.f" severity failure;
    assert ff2 = 1 report "FAIL: u2 generate gr.\F\" severity failure;
    assert w2 = 1 report "FAIL: u2 bound gr.f" severity failure;
    report "u1=" & integer'image(f1) & integer'image(ff1) & integer'image(w1)
      & " u2=" & integer'image(f2) & integer'image(ff2) & integer'image(w2);
    report "PASS";
    wait;
  end process;
end architecture;
