-- fsim: top=bf_vhdl_range_choice_aggregate_of_unconstrained_object(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An aggregate whose sole choice is x'RANGE (or x'REVERSE_RANGE) of an
-- unconstrained formal or port has one element for every index of x's
-- range, known only when it is evaluated (IEEE 1076-2008 9.3.3.3, 16.2.3),
-- not one element. Its index range runs from the smallest to the largest
-- choice in the direction of the index subtype of its base type
-- (9.3.3.3), whatever x's direction.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_range_choice_aggregate_child is
  port (p : in bit_vector; ok : out bit);
end entity;

architecture sim of bf_vhdl_range_choice_aggregate_child is
  signal w : bit_vector(p'length * 2 downto 1);
begin
  w <= p & p;
  ok <= '1' when w = p & (p'range => '1') else '0';
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_range_choice_aggregate_of_unconstrained_object is
end entity;

architecture sim of bf_vhdl_range_choice_aggregate_of_unconstrained_object is
  function nonzero(x : std_logic_vector) return boolean is
  begin
    return x /= (x'range => '0');
  end function;

  function zero(x : bit_vector) return boolean is
  begin
    return x = (x'reverse_range => '0');
  end function;

  -- The constant takes the aggregate's bounds and direction: NATURAL is
  -- ascending, so x'LOW to x'HIGH.
  function shaped(x : bit_vector) return boolean is
    constant ones : bit_vector := (x'range => '1');
    constant back : bit_vector := (x'reverse_range => '0');
  begin
    return ones'length = x'length and ones'ascending
      and ones'left = x'low and ones'right = x'high
      and ones = (1 to x'length => '1')
      and back'ascending and back'left = x'low and back'right = x'high
      and back = (1 to x'length => '0');
  end function;

  -- A descending index subtype gives a descending aggregate: x'HIGH
  -- downto x'LOW.
  subtype down_index is integer range 20 downto 0;
  type down_vector is array (down_index range <>) of bit;
  function down_ones(x : down_vector) return down_vector is
  begin
    return (x'range => '1');
  end function;
  function down_back(x : down_vector) return down_vector is
  begin
    return (x'reverse_range => '1');
  end function;
  function shaped_down(x : down_vector) return boolean is
  begin
    return not down_ones(x)'ascending and down_ones(x)'left = x'high
      and down_ones(x)'right = x'low and down_back(x)'left = x'high
      and down_back(x)'right = x'low and down_ones(x)'length = x'length;
  end function;

  signal ones3 : bit_vector(0 to 2) := "111";
  signal mixed3 : bit_vector(0 to 2) := "101";
  signal ok_ones, ok_mixed : bit;
begin
  u_ones : entity work.bf_vhdl_range_choice_aggregate_child port map (p => ones3, ok => ok_ones);
  u_mixed : entity work.bf_vhdl_range_choice_aggregate_child port map (p => mixed3, ok => ok_mixed);

  process
    variable up : std_logic_vector(2 to 5) := "0000";
    variable down : std_logic_vector(7 downto 4) := "0000";
    variable bup : bit_vector(2 to 5) := "0000";
    variable bdown : bit_vector(7 downto 4) := "0000";
    variable dup : down_vector(3 to 6) := "0000";
    variable ddown : down_vector(9 downto 8) := "00";
  begin
    assert not nonzero(up) and not nonzero(down) report "nonzero of zeros" severity failure;
    up(3) := '1';
    down(7) := 'H';
    assert nonzero(up) and nonzero(down) report "nonzero of non-zeros" severity failure;
    assert zero("0000") and not zero("0010") report "zero" severity failure;
    assert shaped(bup) report "constants over 2 to 5" severity failure;
    assert shaped(bdown) report "constants over 7 downto 4" severity failure;
    assert shaped_down(dup) report "descending index over 3 to 6" severity failure;
    assert shaped_down(ddown) report "descending index over 9 downto 8" severity failure;
    wait for 1 ns;
    assert ok_ones = '1' and ok_mixed = '0'
      report "port aggregate " & to_string(ok_ones) & to_string(ok_mixed) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
