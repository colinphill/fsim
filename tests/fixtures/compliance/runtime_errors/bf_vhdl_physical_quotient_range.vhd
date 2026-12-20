-- fsim-expect-run: top=bf_vhdl_physical_quotient_range std=2008
-- fsim-expect-text: 100000000000
-- SPDX-License-Identifier: Apache-2.0
-- A quotient of two TIME values outside the range of INTEGER cannot be assigned to an INTEGER (IEEE 1076-2008 5.2.3,
-- 9.3.6).
entity bf_vhdl_physical_quotient_range is end entity;
architecture sim of bf_vhdl_physical_quotient_range is
begin
  process
    variable a : time := 100 us;
    variable b : time := 1 fs;
    variable n : integer;
  begin
    n := a / b;
    report integer'image(n);
    wait;
  end process;
end architecture;
