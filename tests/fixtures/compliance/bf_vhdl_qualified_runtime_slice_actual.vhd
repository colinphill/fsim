-- fsim: top=bf_vhdl_qualified_runtime_slice_actual(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- T'(x) with T an unconstrained array subtype is x's value with x's index
-- range (9.3.5): passed to an unconstrained formal, the formal takes the
-- range of a slice whose bounds only run time gives (4.2.2.2).
entity bf_vhdl_qualified_runtime_slice_actual is end;
architecture sim of bf_vhdl_qualified_runtime_slice_actual is
  subtype tb is bit_vector;
  function lb(s : bit_vector) return integer is begin return s'left * 10 + s'right; end;
  function id(s : bit_vector) return bit_vector is begin return s; end;
begin
  process
    variable vb : bit_vector(1 to 8) := "10110100"; variable wb : bit_vector(8 downto 1) := "10110100";
    variable r3 : bit_vector(1 to 3);
    variable p : integer := 5; variable q : integer := 7;
  begin
    r3 := id(tb'(vb(p to q)));
    assert r3 = "010" report "value" severity failure;
    assert lb(tb'(vb(p to q))) = 57 report "ascending" severity failure;
    assert lb(tb'(wb(q downto p))) = 75 report "descending" severity failure;
    assert lb(id(tb'(vb(p to q)))) = 57 report "through call" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
