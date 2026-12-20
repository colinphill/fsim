-- fsim: top=bf_vhdl_1987_function_purity std=1987
-- SPDX-License-Identifier: Apache-2.0
-- VHDL-1987 has no pure functions: one that reads a signal or variable declared outside it is legal there.
entity bf_vhdl_1987_function_purity is
end bf_vhdl_1987_function_purity;

architecture sim of bf_vhdl_1987_function_purity is
  signal s : integer := 4;
begin
  process
    variable outer : integer := 5;
    function f (x : integer) return integer is
    begin
      return x + outer + s;
    end f;
  begin
    assert f(1) = 10 severity failure;
    outer := 6;
    assert f(1) = 11 severity failure;
    assert false report "ACCEPTED" severity note;
    wait;
  end process;
end sim;
