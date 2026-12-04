-- fsim: top=be_r5_vhdl_inout_slice_alias_formal(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.2, 6.6.2, 10.6.2.1: an inout formal takes the index
-- range of its slice actual `mem(p)((w * AW) + AW - 1 downto w * AW)`, known
-- only at run time; an alias of all of it with its own subtype
-- `std_logic_vector(mem_proc'length - 1 downto 0)` is written and read whole,
-- elements by position (Xilinx simprim X_RAMB* prcd_write_ram, gate BE R5).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_inout_slice_alias_formal is
  generic (W : integer := 8; AW : integer := 2);
end entity;
architecture a of be_r5_vhdl_inout_slice_alias_formal is
  type mem_t is array (3 downto 0) of std_logic_vector(W - 1 downto 0);
  procedure prcd_write_ram (
    constant we : in std_logic;
    constant di : in std_logic_vector;
    variable mem_proc : inout std_logic_vector;
    variable old : out std_logic_vector) is
    alias di_tmp : std_logic_vector(di'length - 1 downto 0) is di;
    alias mem_proc_tmp : std_logic_vector(mem_proc'length - 1 downto 0) is mem_proc;
  begin
    old := mem_proc_tmp;
    if we = '1' then
      mem_proc_tmp := di_tmp;
    end if;
  end procedure;
begin
  process
    variable mem : mem_t := (others => "00001100");
    variable p, w : integer;
    variable old : std_logic_vector(AW - 1 downto 0);
  begin
    p := 2; w := 1;
    prcd_write_ram('1', "01", mem(p)((w * AW) + AW - 1 downto (w * AW)), old);
    assert mem(2) = "00000100" report "FAIL mem " & to_string(mem(2)) severity failure;
    assert old = "11" report "FAIL old " & to_string(old) severity failure;
    assert mem(1) = "00001100" report "FAIL other" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
