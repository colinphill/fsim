-- fsim: top=bf_vhdl_constant_bound_std_ulogic_default(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.3, 5.2.1: the default of a scalar subtype is its
-- left bound, here a constant (`range lo to '1'`, lo = 'X'), in a variable
-- of the subtype, an array of it, a record field and an array element; the record's
-- other fields keep their own defaults (audit r24 F1: the whole record went
-- without defaults; before, the field read 'U').
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_constant_bound_std_ulogic_default is
end entity;

architecture sim of bf_vhdl_constant_bound_std_ulogic_default is
  constant lo : std_ulogic := 'X';
  subtype x01c is std_ulogic range lo to '1';
  type r1 is record
    k  : integer;
    x  : x01;
    b  : boolean;
    v  : std_logic_vector(3 downto 0);
    xc : x01c;
  end record;
  type a1 is array (0 to 1) of r1;
  type xa is array (0 to 3) of x01c;
begin
  process
    variable v1 : r1;
    variable va : a1;
    variable sx : x01c;
    variable xv : xa;
  begin
    assert sx = 'X' report "scalar " & std_logic'image(sx) severity failure;
    assert v1.xc = 'X' report "field " & std_logic'image(v1.xc) severity failure;
    assert v1.k = integer'left and v1.x = 'X' and not v1.b and v1.v = "UUUU"
      report "siblings " & integer'image(v1.k) & std_logic'image(v1.x) & boolean'image(v1.b)
      severity failure;
    assert va(1).xc = 'X' and va(1).k = integer'left and va(0).x = 'X'
      report "array element" severity failure;
    assert xv = xa'(others => 'X') report "array of the subtype " & std_logic'image(xv(1))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
