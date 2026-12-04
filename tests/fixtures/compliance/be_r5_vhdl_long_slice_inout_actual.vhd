-- fsim: top=be_r5_vhdl_long_slice_inout_actual(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5, 9.3.4: an inout actual `mem(p)((k * 8) + 7 downto k * 8)`
-- of an element std_logic_vector(W - 1 downto 0), W = 1, is a slice of static
-- length 8 longer than its prefix: evaluating it always fails, which is an
-- error only when the call runs; a branch never taken elaborates and runs
-- (Xilinx simprim X_RAMB16BWE 8-bit column write under default widths, gate
-- BE R5). nvc 1.23.1 and Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_long_slice_inout_actual is
  generic (W : integer := 1);
end entity;
architecture a of be_r5_vhdl_long_slice_inout_actual is
  type mem_t is array (3 downto 0) of std_logic_vector(W - 1 downto 0);
  procedure wr(constant di : in std_logic_vector; variable mem_proc : inout std_logic_vector) is
    alias mem_proc_tmp : std_logic_vector(mem_proc'length - 1 downto 0) is mem_proc;
  begin
    mem_proc_tmp(0) := di(di'low);
  end procedure;
begin
  process
    variable mem : mem_t := (others => (others => '0'));
    variable p : integer := 2;
    variable k : integer := 0;
    variable a_width : integer := 1;
  begin
    if a_width >= W then
      wr("1", mem(p));
    else
      wr("11111111", mem(p)((k * 8) + 7 downto (k * 8)));
    end if;
    assert mem(2) = "1" report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
