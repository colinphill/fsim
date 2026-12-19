-- fsim: top=bf_vhdl_generate_constant_bounds_in_concurrent_statements(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A signal declared in a for generate body with bounds from a constant of
-- the body has the bounds of its own iteration (IEEE 1076-2008 11.8,
-- 14.5.3): aggregates, slices and port maps of concurrent statements use
-- that iteration's length, ascending or descending.
entity bf_vhdl_generate_constant_bounds_child is
  port (p : in bit_vector; q : out bit_vector);
end;
architecture sim of bf_vhdl_generate_constant_bounds_child is
begin
  q <= not p;
end;

entity bf_vhdl_generate_constant_bounds_in_concurrent_statements is end;
architecture sim of bf_vhdl_generate_constant_bounds_in_concurrent_statements is
  signal s : bit_vector(15 downto 0) := x"8421";
  signal lengths, ones, slices, mapped : bit_vector(2 to 5);
begin
  gg : for g in 2 to 5 generate
    constant k : integer := g + 1;
    signal o : bit_vector(0 to k);
    signal o2 : bit_vector(k downto 0);
    signal o3 : bit_vector(0 to k);
  begin
    o <= (others => '1');
    o2 <= s(k downto 0);
    u : entity work.bf_vhdl_generate_constant_bounds_child
      port map (p => o, q => o3);
    lengths(g) <= '1' when o'length = g + 2 and o2'length = g + 2 else '0';
    ones(g) <= '1' when o = (0 to k => '1') else '0';
    slices(g) <= '1' when o2 = s(k downto 0) else '0';
    mapped(g) <= '1' when o3 = (0 to k => '0') else '0';
  end generate;

  process
  begin
    wait for 1 ns;
    assert lengths = "1111"
      report "lengths " & to_string(lengths) severity failure;
    assert ones = "1111" report "ones " & to_string(ones) severity failure;
    assert slices = "1111"
      report "slices " & to_string(slices) severity failure;
    assert mapped = "1111"
      report "mapped " & to_string(mapped) severity failure;
    report "PASS";
    wait;
  end process;
end;
