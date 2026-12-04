-- fsim-expect-run: top=be_r5_vhdl_null_element_index_inout_actual_executed std=2008
-- fsim-expect-text: VHDL index lies outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4, 5.3.2.2: the call evaluates its inout actual
-- `memp(i)(0)`, an index of a null array: a run-time error. nvc 1.23.1:
-- "index 0 outside of NATURAL range -1 downto 0" (gate BE R5).
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_null_element_index_inout_actual_executed is
  generic (W : integer := 0);
end entity;
architecture a of be_r5_vhdl_null_element_index_inout_actual_executed is
  type par_t is array (3 downto 0) of std_logic_vector(W - 1 downto 0);
  procedure wr(constant dip : in std_logic; variable memp_proc : inout std_logic) is
  begin
    memp_proc := dip;
  end procedure;
begin
  process
    variable memp : par_t;
    variable i : integer := 2;
    variable sel : integer := 1;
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
