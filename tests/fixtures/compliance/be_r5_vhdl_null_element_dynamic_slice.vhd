-- fsim: top=be_r5_vhdl_null_element_dynamic_slice(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 8.5: a slice with run-time bounds of an element that
-- is a null array (`memp(i)(k * 4 + 3 downto k * 4)` with elements
-- std_logic_vector(W - 1 downto 0), W = 0, as Xilinx simprim X_RAMB18E1 under
-- its default widths) is an error only when it is evaluated; a case
-- alternative never taken elaborates and runs (gate BE R5). nvc 1.23.1 and
-- Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_null_element_dynamic_slice is
  generic (W : integer := 0);
end entity;
architecture a of be_r5_vhdl_null_element_dynamic_slice is
  type par_t is array (3 downto 0) of std_logic_vector(W - 1 downto 0);
  procedure rd(variable d : inout std_logic_vector(7 downto 0);
               constant memp : in par_t; constant sel : in integer) is
    variable i, k : integer;
  begin
    i := 2; k := 0;
    case sel is
      when 4 => d(3 downto 0) := memp(i)((k * 4) + 3 downto k * 4);
      when others => d(1) := '1';
    end case;
  end procedure;
begin
  process
    variable d : std_logic_vector(7 downto 0) := (others => '0');
    variable m : par_t;
  begin
    rd(d, m, 0);
    assert d(1) = '1' report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
