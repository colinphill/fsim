-- fsim: top=bf_vhdl_unexecuted_call_lengths std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Calls whose actual's length depends on a generic and does not match the constrained formal's
-- (IEEE 1076-2008 4.2.2.2, 5.3.2.2): the error is the call's execution, so a branch the generic
-- excludes is no error.
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_unexecuted_call_lengths is
  generic (width : positive := 5);
end entity;
architecture test of bf_vhdl_unexecuted_call_lengths is
  signal calls : natural := 0;
  procedure take(value : in std_logic_vector(7 downto 0)) is
  begin
    assert value'length = 8 severity failure;
  end procedure;
  procedure give(variable value : out std_logic_vector(7 downto 0)) is
  begin
    value := x"A5";
  end procedure;
  function count(value : std_logic_vector(7 downto 0)) return natural is
  begin
    return value'length;
  end function;
begin
  process is
    variable data : std_logic_vector(width - 1 downto 0) := (others => '1');
    variable whole : std_logic_vector(7 downto 0);
    variable total : natural := 0;
  begin
    whole := (others => '0');
    whole(width - 1 downto 0) := data;
    take(whole);
    if width = 8 then
      take(data);
      take(data(width - 1 downto 0));
      give(data);
      total := total + count(data);
      total := total + count(data(width - 1 downto 0));
    else
      total := total + count(whole);
    end if;
    assert total = 8 report integer'image(total) severity error;
    report "PASS";
    wait;
  end process;
end architecture;
