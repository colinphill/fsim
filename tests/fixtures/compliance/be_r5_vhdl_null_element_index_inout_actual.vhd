-- fsim: top=be_r5_vhdl_null_element_index_inout_actual(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4, 5.3.2.2: an index of an element that is a null array
-- (`memp(i)(0)`, elements std_logic_vector(W - 1 downto 0), W = 0) as the
-- actual of an inout formal is an error only when the call evaluates it; a
-- case alternative never taken elaborates and runs (Xilinx simprim X_RAMB*
-- prcd_write_ram_col(.., memp(p)(0)) under default widths, gate BE R5).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_null_element_index_inout_actual is
  generic (W : integer := 0);
end entity;
architecture a of be_r5_vhdl_null_element_index_inout_actual is
  type par_t is array (3 downto 0) of std_logic_vector(W - 1 downto 0);
  procedure wr(constant dip : in std_logic; variable memp_proc : inout std_logic) is
  begin
    memp_proc := dip;
  end procedure;
begin
  process
    variable memp : par_t;
    variable i : integer := 2;
    variable sel : integer := 0;
    variable d : std_logic := '0';
  begin
    case sel is
      when 1 => wr('1', memp(i)(0));
      when others => d := '1';
    end case;
    assert d = '1' report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
