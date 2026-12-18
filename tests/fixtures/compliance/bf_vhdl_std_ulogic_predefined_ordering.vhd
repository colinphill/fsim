-- fsim: top=bf_vhdl_std_ulogic_predefined_ordering(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- STD_ULOGIC values order by their positions (U X 0 1 Z W L H -, 16.7),
-- metavalues too, and so do arrays of them, element by element (9.2.3).
library ieee; use ieee.std_logic_1164.all;
entity bf_vhdl_std_ulogic_predefined_ordering is end;
architecture sim of bf_vhdl_std_ulogic_predefined_ordering is
  signal s : std_logic := 'H';
begin
  process
    variable x : std_logic := 'X'; variable y : std_logic := '1'; variable z : std_ulogic := '-';
    variable a : std_logic_vector(1 to 3) := "0X1"; variable b : std_logic_vector(1 to 3) := "01Z";
    variable v : std_logic_vector(1 to 8) := "UX01ZWLH"; variable i : integer := 2; variable j : integer := 5;
  begin
    assert x < y report "X < 1" severity failure;
    assert not (y < x) report "not 1 < X" severity failure;
    assert x <= x report "X <= X" severity failure;
    assert y >= x report "1 >= X" severity failure;
    assert z > s report "- > H" severity failure;
    assert v(i) < v(j) report "elements" severity failure;
    assert not (v(j) <= v(i)) report "elements reversed" severity failure;
    assert a < b report "vectors" severity failure;
    assert b > a report "vectors reversed" severity failure;
    assert 'U' < x report "U < X" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
