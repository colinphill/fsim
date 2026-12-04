-- fsim: top=be_r5_vhdl_null_element_slice(a)
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 8.5: a slice of a null array element (the element
-- subtype `std_logic_vector(DW - 1 downto 0)` with DW = 0, as Xilinx simprim
-- X_RAMB16BWE has under its default DATA_WIDTH generics) is an error only
-- when it is evaluated; a branch never taken (`INIT_FILE /= "NONE"`)
-- elaborates and runs (gate BE R5). nvc 1.23.1 and Vivado xsim 2025.2.1
-- print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_null_element_slice is
  generic (INIT_FILE : string := "NONE"; DW : integer := 0);
end entity;
architecture a of be_r5_vhdl_null_element_slice is
  constant ww : integer := DW;
  type tmp_t is array (3 downto 0) of std_logic_vector(ww - 1 downto 0);
  type arr_t is array (3 downto 0) of std_logic_vector(0 downto 0);
  function init(n : integer; w : integer; t : tmp_t) return arr_t is
    variable m : arr_t := (others => (others => '0'));
  begin
    if INIT_FILE = "NONE" then
      m := (others => (others => '1'));
    else
      for i in 0 to n - 1 loop
        m(i)(w - 1 downto 0) := t(i)(w - 1 downto 0);
      end loop;
    end if;
    return m;
  end function;
begin
  process
    variable t : tmp_t;
    variable m : arr_t;
  begin
    m := init(4, 1, t);
    assert m = (arr_t'range => "1") report "init" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
