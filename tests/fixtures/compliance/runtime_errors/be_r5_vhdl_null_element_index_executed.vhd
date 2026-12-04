-- fsim-expect-run: top=be_r5_vhdl_null_element_index_executed std=2008
-- fsim-expect-text: VHDL value length does not match the length of its target
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4, 10.6.2.1: an element of an array of null arrays has no
-- elements; assigning it to a one-element target fails when the assignment
-- executes. nvc 1.23.1: "value length 0 does not match target length 1" at
-- run time (with a locally static element range nvc reports it at analysis);
-- Vivado xsim 2025.2.1 accepts it (xsim deviation, gate BE R5).
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_null_element_index_executed is
  generic (W : integer := 0);
end entity;
architecture a of be_r5_vhdl_null_element_index_executed is
  type par_t is array (3 downto 0) of std_logic_vector(W - 1 downto 0);
  procedure rd(variable d : inout std_logic_vector(7 downto 0);
               constant memp : in par_t; constant sel : in integer) is
    variable i : integer;
  begin
    case sel is
      when 8 => i := 2;
                d(0 downto 0) := memp(i);
      when others => d(1) := '1';
    end case;
  end procedure;
begin
  process
    variable d : std_logic_vector(7 downto 0) := (others => '0');
    variable m : par_t;
  begin
    rd(d, m, 8);
    report "after";
    wait;
  end process;
end architecture;
