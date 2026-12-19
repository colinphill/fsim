-- fsim: top=bf_vhdl_range_choice_aggregate_of_unconstrained_object(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An aggregate whose sole choice is x'RANGE (or x'REVERSE_RANGE) of an
-- unconstrained formal or port has x's index range, known only when it is
-- evaluated (IEEE 1076-2008 9.3.3.3, 16.2.3): every element of that range,
-- not one element.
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

  -- The constant takes the aggregate's bounds and direction.
  function shaped(x : bit_vector; l, r : integer) return boolean is
    constant ones : bit_vector := (x'range => '1');
    constant back : bit_vector := (x'reverse_range => '0');
  begin
    return ones'length = x'length and ones'left = l and ones'right = r
      and ones = (1 to x'length => '1')
      and back'left = r and back'right = l and back = (1 to x'length => '0');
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
  begin
    assert not nonzero(up) and not nonzero(down) report "nonzero of zeros" severity failure;
    up(3) := '1';
    down(7) := 'H';
    assert nonzero(up) and nonzero(down) report "nonzero of non-zeros" severity failure;
    assert zero("0000") and not zero("0010") report "zero" severity failure;
    assert shaped(bup, 2, 5) report "constants over 2 to 5" severity failure;
    assert shaped(bdown, 7, 4) report "constants over 7 downto 4" severity failure;
    wait for 1 ns;
    assert ok_ones = '1' and ok_mixed = '0'
      report "port aggregate " & to_string(ok_ones) & to_string(ok_mixed) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
