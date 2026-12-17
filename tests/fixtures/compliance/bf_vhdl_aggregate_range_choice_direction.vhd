-- fsim: top=bf_vhdl_aggregate_range_choice_direction(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.3: an aggregate actual of an unconstrained STRING
-- formal is in none of the listed contexts, and an element association
-- whose expression has the element type does not give its direction: the
-- index range has the direction of the index subtype (POSITIVE, ascending)
-- and the smallest and largest choices as bounds, also for a choice written
-- downto and for one known only at run time (xsim 2025.2 agrees; nvc
-- 1.23.1 takes the choice's direction, contrary to 9.3.3.3).
entity bf_vhdl_aggregate_range_choice_direction is
end entity;

architecture sim of bf_vhdl_aggregate_range_choice_direction is
  function b(s : string) return string is
  begin
    return integer'image(s'left) & ":" & integer'image(s'right) & ":"
      & boolean'image(s'ascending) & ":" & s;
  end function;
begin
  process
    variable n : integer := 3;
  begin
    assert b((n to n + 2 => 'r')) = "3:5:true:rrr" report "up " & b((n to n + 2 => 'r')) severity failure;
    assert b((n + 2 downto n => 'd')) = "3:5:true:ddd" report "down " & b((n + 2 downto n => 'd')) severity failure;
    assert b((5 downto 3 => 's')) = "3:5:true:sss" report "static " & b((5 downto 3 => 's')) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
