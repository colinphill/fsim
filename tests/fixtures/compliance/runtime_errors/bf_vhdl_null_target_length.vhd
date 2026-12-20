-- fsim-expect-run: top=bf_vhdl_null_target_length std=2008
-- fsim-expect-text: VHDL array length does not match its target's length
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1: a value of three elements assigned to a null array
-- variable is an error, also when only the call of a function gives the value.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_vhdl_null_target_length is end entity;
architecture sim of bf_vhdl_null_target_length is
  function copy(t : unsigned) return unsigned is
    variable v : unsigned(t'length - 1 downto 0) := (others => '0');
  begin
    return v;
  end function;
begin
  process
    variable empty : unsigned(0 downto 1);
    variable three : unsigned(2 downto 0);
  begin
    empty := copy(empty);
    report "a null value fits";
    empty := copy(three);
    report "never reached";
    wait;
  end process;
end architecture;
