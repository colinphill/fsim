-- fsim: top=bf_vhdl_std_ulogic_literal_default_and_subrange(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A character literal is a value of the enumeration type its context gives
-- it (IEEE 1076-2008 9.3.2): '1' is a legal default of a STD_ULOGIC formal
-- (6.5.2), and '0' to '1' is a range within `std_ulogic range 'X' to '1'`
-- (5.2.1), whose positions are 1 to 3 (16.7).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_ulogic_literal_default_and_subrange is
end entity;

architecture sim of bf_vhdl_std_ulogic_literal_default_and_subrange is
  subtype my01 is std_ulogic range 'X' to '1';
  subtype s2 is my01 range '0' to '1';
  subtype s3 is my01 range '1' downto 'X';
  function h(cin : std_ulogic := '1') return std_ulogic is
  begin
    return cin;
  end function;
  function h2(n : integer; cin : std_ulogic := 'Z') return std_ulogic is
  begin
    return cin;
  end function;
  procedure p(o : out std_ulogic; cin : in std_ulogic := 'L') is
  begin
    o := cin;
  end procedure;
begin
  process
    variable v : s2;
    variable u : s3;
    variable w : X01 range '1' to '1';
    variable r : std_ulogic;
  begin
    p(r);
    assert h = '1' and h2(1) = 'Z' and h('0') = '0' and r = 'L'
      report "defaults: " & std_ulogic'image(h) & std_ulogic'image(h2(1))
        & std_ulogic'image(r)
      severity failure;
    assert v = '0' and u = '1' and w = '1' and s2'low = '0' and s3'low = 'X'
      report "subranges: " & std_ulogic'image(v) & std_ulogic'image(u)
        & std_ulogic'image(w)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
