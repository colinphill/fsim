-- fsim: top=bf_vhdl_physical_quotient_contexts std=2008
-- SPDX-License-Identifier: Apache-2.0
-- The quotient of two values of a physical type is an integer (IEEE 1076-2008 9.2.7) wherever one is needed: as an
-- element of an aggregate, an actual, an index and an operand.
entity bf_vhdl_physical_quotient_contexts is end entity;
architecture sim of bf_vhdl_physical_quotient_contexts is
  type span is record low, high : time; count : natural; step : time; end record;
  type integers is array (0 to 2) of integer;
  type resistance is range 0 to 1000000000 units ohm; kohm = 1000 ohm; end units;
  function next_of(n : integer) return integer is begin return n + 1; end function;
begin
  process
    variable low : time := 1 ns;
    variable high : time := 9 ns;
    variable step : time := 1 ns;
    variable s : span;
    variable v : integers;
    variable r : resistance := 9 kohm;
    variable n : natural := 0;
  begin
    s := (low, high, (high - low + step) / step, step);
    assert s.count = 9 and s.step = 1 ns severity failure;
    s := (count => high / low, low => low, high => high, step => step);
    assert s.count = 9 severity failure;
    v := (high / low, (high - low) / (2 ns), r / (2 ohm));
    assert v = (9, 4, 4500) severity failure;
    assert next_of(-high / low) = -8 severity failure;
    v(high / (4 ns)) := 7;
    assert v = (9, 4, 7) severity failure;
    assert 3 + (100 us / (1 fs)) / 100000 = 1000003 severity failure;
    for i in 1 to high / step loop
      n := n + i;
    end loop;
    for i in (high - low) / (2 ns) - 1 downto low / high loop
      n := n + i;
    end loop;
    assert n = 51 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
