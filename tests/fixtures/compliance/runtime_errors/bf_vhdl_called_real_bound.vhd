-- fsim-expect-run: top=bf_vhdl_called_real_bound std=2008
-- fsim-expect-text: range
-- SPDX-License-Identifier: Apache-2.0
-- A value assigned to a variable lies in the range of its subtype, also where a function call gives
-- a REAL bound (IEEE 1076-2008 10.6.2.1, 5.2.5.1).
entity bf_vhdl_called_real_bound is
end entity;

architecture test of bf_vhdl_called_real_bound is
  function above(x : real) return real is
  begin
    return x + 1.0;
  end function;
  subtype level is real range above(2.0) to 90.0;
begin
  process
    variable held : level := 4.0;
  begin
    held := 2.5;
    report "the value was accepted";
    wait;
  end process;
end architecture;
