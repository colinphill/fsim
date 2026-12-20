-- fsim: top=bf_vhdl_real_integer_array_conversion std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.6: arrays whose elements are REAL and INTEGER convert element by element; the result of a
-- conversion to an unconstrained type has the operand's length.
entity bf_vhdl_real_integer_array_conversion is end entity;
architecture sim of bf_vhdl_real_integer_array_conversion is
  type integers is array (natural range <>) of integer;
  type naturals is array (natural range <>) of natural;
  type reals is array (natural range <>) of real;
begin
  process
    variable i : integers(0 to 5) := (0, 1, 2, 3, 4, 5);
    variable n : naturals(0 to 5);
    variable r : reals(0 to 2) := (1.4, 2.6, 9.9);
  begin
    n(0 to 2) := naturals(r);
    assert n(0 to 2) = (1, 3, 10) severity failure;
    r := reals(i(3 to 5));
    assert r = (3.0, 4.0, 5.0) severity failure;
    i(4 to 5) := integers(r(0 to 1));
    assert i = (0, 1, 2, 3, 3, 4) severity failure;
    n := naturals(i);
    assert n(5) = 4 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
