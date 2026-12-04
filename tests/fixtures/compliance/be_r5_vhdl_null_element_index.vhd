-- fsim: top=be_r5_vhdl_null_element_index(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 8.4, 10.6.2.1: an element of an array whose
-- elements are null arrays (`std_logic_vector(W - 1 downto 0)` with W = 0, as
-- Xilinx simprim X_RAMB16BWE's parity memory has under its default DATA_WIDTH
-- generics) is a null array; assigning it to a one-element target is an error
-- only when the assignment executes, and a case alternative never taken
-- elaborates and runs (gate BE R5). nvc 1.23.1 and Vivado xsim 2025.2.1 print
-- "R11 '1' len 0".
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_null_element_index is
  generic (W : integer := 0);
end entity;
architecture a of be_r5_vhdl_null_element_index is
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
    rd(d, m, 0);
    assert d(1) = '1' and m(1)'length = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
