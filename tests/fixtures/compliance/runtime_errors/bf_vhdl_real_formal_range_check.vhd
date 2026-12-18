-- fsim-expect-run: top=bf_vhdl_real_formal_range_check std=2008
-- fsim-expect-text: VHDL value outside of the REAL subtype range
-- SPDX-License-Identifier: Apache-2.0
-- An actual outside a REAL formal's range is an error (4.2.2.1, 14.6).
entity bf_vhdl_real_formal_range_check is
end entity;

architecture sim of bf_vhdl_real_formal_range_check is
  function fr(x : real range 0.0 to 1.0) return natural is
  begin
    return 9;
  end function;
begin
  process
    variable r : real := 0.5;
    variable n : natural;
  begin
    n := fr(r);
    report "in range: " & integer'image(n);
    r := 2.0;
    n := fr(r);
    report "FAIL: no range error " & integer'image(n) severity error;
    wait;
  end process;
end architecture;
