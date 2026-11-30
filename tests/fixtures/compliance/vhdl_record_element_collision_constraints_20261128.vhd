-- fsim: top=vhdl_record_element_collision_constraints_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4.3, 5.3.3: a record constraint names each element it
-- constrains by its identifier, so in rec_t(f(0 to 1), \F\(1 to 5)) the
-- element f (a bit_vector) gets the index range 0 to 1 and \F\ (a
-- std_logic_vector) 1 to 5. Objects of the constrained subtype, a port of
-- the unconstrained type whose element ranges come from its actual
-- (6.5.6.3), and an element-constrained subtype of a record with an
-- unconstrained element (rec_t(\F\(0 to 2)) of a partly constrained
-- record) keep each element's own range. One assertion per form. Vivado
-- xsim 2025.2.1 passes every check.
library ieee;
use ieee.std_logic_1164.all;

package vhdl_record_element_collision_constraints_pkg is
  type rec_t is record
    f : bit_vector;
    \F\ : std_logic_vector;
  end record;
  subtype rec_c is rec_t(f(0 to 1), \F\(1 to 5));
  type part_t is record
    f : integer;
    \F\ : std_logic_vector;
  end record;
  subtype part_c is part_t(\F\(0 to 2));
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_constraints_pkg.all;

entity vhdl_record_element_collision_constraints_sub is
  port (p : in rec_t; len_f, len_ff, left_ff : out integer);
end entity;

architecture rtl of vhdl_record_element_collision_constraints_sub is
begin
  len_f <= p.f'length;
  len_ff <= p.\F\'length;
  left_ff <= p.\F\'left;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_constraints_pkg.all;

entity vhdl_record_element_collision_constraints_20261128 is
end entity;

architecture sim of vhdl_record_element_collision_constraints_20261128 is
  signal s : rec_c := (f => "10", \F\ => "01101");
  signal pl_f, pl_ff, pl_left : integer;
begin
  u : entity work.vhdl_record_element_collision_constraints_sub
    port map (p => s, len_f => pl_f, len_ff => pl_ff, left_ff => pl_left);
  process
    variable v : rec_c;
    variable w : part_c;
  begin
    wait for 1 ns;
    assert v.f'length = 2 report "FAIL: v.f'length" severity failure;
    assert v.\F\'length = 5 report "FAIL: v.\F\'length" severity failure;
    assert v.f'right = 1 report "FAIL: v.f'right" severity failure;
    assert v.\F\'right = 5 report "FAIL: v.\F\'right" severity failure;
    assert s.\F\(5) = '1' and s.\F\(1) = '0' report "FAIL: s.\F\ index" severity failure;
    assert s.f(0) = '1' report "FAIL: s.f index" severity failure;
    assert pl_f = 2 report "FAIL: port p.f'length" severity failure;
    assert pl_ff = 5 report "FAIL: port p.\F\'length" severity failure;
    assert pl_left = 1 report "FAIL: port p.\F\'left" severity failure;
    w.f := 42;
    w.\F\ := "101";
    assert w.\F\'length = 3 report "FAIL: part w.\F\'length" severity failure;
    assert w.f = 42 report "FAIL: part w.f" severity failure;
    report "v=" & integer'image(v.f'length) & "/" & integer'image(v.\F\'length)
      & " port=" & integer'image(pl_f) & "/" & integer'image(pl_ff) & "/"
      & integer'image(pl_left);
    report "PASS";
    wait;
  end process;
end architecture;
