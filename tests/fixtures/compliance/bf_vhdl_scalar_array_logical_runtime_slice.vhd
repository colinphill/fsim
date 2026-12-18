-- fsim: top=bf_vhdl_scalar_array_logical_runtime_slice(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A logical operator with a scalar operand of the element type applies it to
-- every element of the array operand, here a slice whose bounds only run
-- time gives, and the result has that operand's index range (9.2.2).
library ieee; use ieee.std_logic_1164.all;
entity bf_vhdl_scalar_array_logical_runtime_slice is end;
architecture sim of bf_vhdl_scalar_array_logical_runtime_slice is
  function lb(s : bit_vector) return integer is begin return s'left; end;
  function rl(s : std_ulogic_vector) return integer is begin return s'right; end;
begin
  process
    variable vb : bit_vector(1 to 8) := "10110100";
    variable vl : std_logic_vector(1 to 8) := "UX01ZWLH";
    variable p : integer := 5; variable q : integer := 7;
    variable r3 : bit_vector(1 to 3); variable l3 : std_logic_vector(1 to 3);
  begin
    r3 := vb(p to q) and '1';
    assert r3 = "010" report "and scalar" severity failure;
    r3 := '1' xor vb(p to q);
    assert r3 = "101" report "xor scalar left" severity failure;
    assert lb(vb(p to q) or '0') = 5 report "left bound" severity failure;
    assert (vb(p to q) or '0') = vb(p to q) report "or identity" severity failure;
    l3 := vl(p to q) and '1';
    assert l3 = "XX0" report "std_logic and" severity failure;
    l3 := '0' or vl(p to q);
    assert l3 = "XX0" report "std_logic or" severity failure;
    assert rl('1' and vl(p to q)) = 3 report "1164 result range" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
