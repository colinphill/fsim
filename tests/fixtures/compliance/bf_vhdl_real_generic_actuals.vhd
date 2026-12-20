-- fsim: top=bf_vhdl_real_generic_actuals std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A REAL generic's actual may be an expression of a generate parameter, and
-- the generic may be used wherever a REAL constant may (IEEE 1076-2008
-- 6.5.6.2, 11.9).
entity bf_vhdl_real_generic_actuals_unit is
  generic (index : positive; low : real; high : real := 2.0; step : time);
end entity;

architecture test of bf_vhdl_real_generic_actuals_unit is
  constant total : real := low + high;
  signal started : boolean := false;
begin
  process
    variable copy : real;
  begin
    copy := low;
    assert copy = real(index) + 2.0 report "wrong generic value" severity failure;
    assert total = real(index) * 1.5 + 2.0 report "wrong sum" severity failure;
    assert low + 1.0 = high + (3.0 + real(index) * 0.5)
      report "wrong operand" severity failure;
    assert integer(low * 10.0) = index * 10 + 20
      report "wrong conversion" severity failure;
    assert (low > 3.5) = (index = 2) report "wrong comparison" severity failure;
    wait for step;
    assert now = index * 2 ns report "wrong time" severity failure;
    started <= true;
    wait;
  end process;
end architecture;

entity bf_vhdl_real_generic_actuals is
end entity;

architecture test of bf_vhdl_real_generic_actuals is
begin
  copies : for i in 1 to 2 generate
    constant half : real := real(i) * 0.5;
  begin
    unit : entity work.bf_vhdl_real_generic_actuals_unit
      generic map (i, real(i) + 2.0, half, i * 2 ns);
  end generate;

  process
  begin
    wait for 10 ns;
    report "PASS";
    wait;
  end process;
end architecture;
