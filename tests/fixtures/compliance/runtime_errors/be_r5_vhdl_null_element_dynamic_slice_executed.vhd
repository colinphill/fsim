-- fsim-expect-run: top=be_r5_vhdl_null_element_dynamic_slice_executed std=2008
-- fsim-expect-text: VHDL index is outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5: a slice that is not null of an element that is a null
-- array (bounds 3 downto 0 of std_logic_vector(-1 downto 0)) is an error when
-- it is evaluated. nvc 1.23.1: "index 3 outside of INTEGER range -1 downto 0";
-- Vivado xsim 2025.2.1: "Index 3 out of bound -1 downto 0" (gate BE R5).
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_null_element_dynamic_slice_executed is
  generic (W : integer := 0);
end entity;
architecture a of be_r5_vhdl_null_element_dynamic_slice_executed is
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
    rd(d, m, 4);
    assert d(1) = '1' report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
