-- fsim: top=be_r5_vhdl_inout_slice_actuals(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.7.1, 8.5: the actual of an inout formal may be a slice
-- name, with bounds known only at run time (`x(k downto k)`) or of a selected
-- element (`mem(i)(0 downto 0)`, `mem(2)(k * 2 + 1 downto k * 2)`); the value
-- the formal leaves is written to those elements (Xilinx simprim
-- X_RAMB16BWE's prcd_write_ram_col calls, gate BE R5). nvc 1.23.1 and Vivado
-- xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_inout_slice_actuals is
end entity;
architecture a of be_r5_vhdl_inout_slice_actuals is
  type mem_t is array (3 downto 0) of std_logic_vector(0 downto 0);
  type wide_t is array (0 to 3) of std_logic_vector(3 downto 0);
  procedure wr(constant di : in std_logic_vector; variable m : inout std_logic_vector) is
    alias mt : std_logic_vector(m'length - 1 downto 0) is m;
    alias dt : std_logic_vector(di'length - 1 downto 0) is di;
  begin
    for n in 0 to di'length - 1 loop
      mt(n) := dt(n) xor mt(n);
    end loop;
  end procedure;
begin
  process
    variable mem : mem_t := (others => "0");
    variable wide : wide_t := (others => "0101");
    variable x : std_logic_vector(3 downto 0) := "0000";
    variable y : std_logic_vector(0 to 7) := "00000000";
    variable i, k : integer;
  begin
    i := 1; k := 2;
    wr("1", x(k downto k));
    assert x = "0100" report "FAIL x " & to_string(x) severity failure;
    wr("1", mem(2)(0 downto 0));
    wr("1", mem(i)(0 downto 0));
    k := 0;
    wr("1", mem(3)(k downto k));
    wr("1", mem(i)((k * 1) + 1 - 1 downto k * 1));
    assert mem(0) = "0" and mem(1) = "0" and mem(2) = "1" and mem(3) = "1"
      report "FAIL mem" severity failure;
    k := 1;
    wr("11", wide(i)(k * 2 + 1 downto k * 2));
    assert wide(1) = "1001" and wide(0) = "0101"
      report "FAIL wide " & to_string(wide(1)) severity failure;
    k := 5;
    wr("11", y(k to k + 1));
    assert y = "00000110" report "FAIL y " & to_string(y) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
