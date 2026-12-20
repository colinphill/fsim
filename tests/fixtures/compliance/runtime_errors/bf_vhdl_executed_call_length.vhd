-- fsim-expect-run: top=bf_vhdl_executed_call_length std=2008
-- fsim-expect-text: VHDL actual length does not match its formal's length
-- SPDX-License-Identifier: Apache-2.0
-- A call whose actual's length depends on a generic and does not match the constrained formal's
-- is an error when it is executed (IEEE 1076-2008 4.2.2.2, 5.3.2.2).
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_executed_call_length is
  generic (width : positive := 5);
end entity;
architecture test of bf_vhdl_executed_call_length is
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
    if width = 5 then
      take(data);
    end if;
    report "PASS";
    wait;
  end process;
end architecture;
