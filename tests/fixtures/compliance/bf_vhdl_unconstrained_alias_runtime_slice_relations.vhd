-- fsim: top=bf_vhdl_unconstrained_alias_runtime_slice_relations(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An alias whose subtype indication is unconstrained (or absent) has the
-- aliased object's index range (6.6.2): its slices whose bounds only run
-- time gives compare by their elements (9.2.3).
entity bf_vhdl_unconstrained_alias_runtime_slice_relations is end;
architecture sim of bf_vhdl_unconstrained_alias_runtime_slice_relations is
  constant c3 : bit_vector(1 to 3) := "101";
begin
  process
    variable vb : bit_vector(1 to 8) := "10110100";
    alias au : bit_vector is vb;
    alias an is vb;
    variable k : integer := 1; variable m : integer := 3; variable p : integer := 5; variable q : integer := 7;
  begin
    assert not (au(k to m) = au(p to q)) report "alias slices" severity failure;
    assert au(k to m) = c3 report "alias slice vs constant" severity failure;
    assert not (au(k to m + 5) = "011") report "lengths differ" severity failure;
    assert an(p to q) = "010" report "alias without subtype" severity failure;
    assert au(p to q) < au(k to m) report "ordering" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
