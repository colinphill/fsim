-- fsim: top=vhdl_record_element_collision_binding_20261128_cfg std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4.3, 6.5.7.1, 7.3.2: in the port map of a binding
-- indication the formal part `i.\F\` names the element \F\ of the
-- entity's record port i and `i.f` the element f (f : integer, \F\ : a
-- 5-element std_logic_vector); the actuals are the component's local
-- ports, whole (co) or by element (ci.\F\). The binding indications are
-- those of a configuration specification (u4) and of a component
-- configuration of a configuration declaration (u5, 3.4.3). The leaf
-- adds 1 to f and inverts \F\. One assertion per form. Expected values
-- from the LRM: Vivado xsim 2025.2.1 rejects the partial association of
-- a component port in a binding indication as unsupported (VRFC 10-1223);
-- not verified on a commercial simulator.
library ieee;
use ieee.std_logic_1164.all;

package vhdl_record_element_collision_binding_pkg is
  type rec_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
  end record;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_binding_pkg.all;

entity vhdl_record_element_collision_binding_leaf is
  port (i : in rec_t; o : out rec_t);
end entity;

architecture rtl of vhdl_record_element_collision_binding_leaf is
begin
  o.f <= i.f + 1;
  o.\F\ <= not i.\F\;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_binding_pkg.all;

entity vhdl_record_element_collision_binding_20261128 is
end entity;

architecture sim of vhdl_record_element_collision_binding_20261128 is
  component leaf_c is
    port (ci : in rec_t; co : out rec_t);
  end component;
  for u4 : leaf_c use entity work.vhdl_record_element_collision_binding_leaf(rtl)
    port map (i.\F\ => ci.\F\, i.f => ci.f, o.f => co.f, o.\F\ => co.\F\);
  signal s4 : rec_t := (f => 10, \F\ => "11000");
  signal s5 : rec_t := (f => 20, \F\ => "10100");
  signal r4, r5 : rec_t;
begin
  u4 : leaf_c
    port map (ci => s4, co => r4);
  u5 : leaf_c
    port map (ci => s5, co => r5);
  process
  begin
    wait for 1 ns;
    assert r4.f = 11 report "FAIL: specification binding o.f" severity failure;
    assert r4.\F\ = "00111" report "FAIL: specification binding o.\F\" severity failure;
    assert r5.f = 21 report "FAIL: configuration binding o.f" severity failure;
    assert r5.\F\ = "01011" report "FAIL: configuration binding o.\F\" severity failure;
    report "r4=" & integer'image(r4.f) & "/" & to_string(r4.\F\)
      & " r5=" & integer'image(r5.f) & "/" & to_string(r5.\F\);
    report "PASS";
    wait;
  end process;
end architecture;

configuration vhdl_record_element_collision_binding_20261128_cfg of
    vhdl_record_element_collision_binding_20261128 is
  for sim
    for u5 : leaf_c
      use entity work.vhdl_record_element_collision_binding_leaf(rtl)
        port map (i.f => ci.f, i.\F\ => ci.\F\, o => co);
    end for;
  end for;
end configuration;
