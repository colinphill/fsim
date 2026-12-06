-- fsim: top=bf_vhdl_shaped_alias_dynamic_slice_compare(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2, 8.5, 9.2.3, 16.8.5.2: an unconstrained formal's alias
-- sliced with run-time bounds (UVVM matching_values) compared with "/=" and
-- NUMERIC_STD std_match against another such slice. fsim either refused the
-- generic body or compared the wrong elements when one operand was a run-time
-- slice of a static-length object and the other a run-time-shaped value.
-- nvc 1.23.1 and Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
package bf_sadsc_pkg is
  function mv(constant value1 : in std_logic_vector;
              constant value2 : in std_logic_vector) return boolean;
  function eq(constant value1 : in std_logic_vector;
              constant value2 : in std_logic_vector) return boolean;
end package;
package body bf_sadsc_pkg is
  function mv(constant value1 : in std_logic_vector;
              constant value2 : in std_logic_vector) return boolean is
    alias a_value1 : std_logic_vector(value1'length - 1 downto 0) is value1;
    alias a_value2 : std_logic_vector(value2'length - 1 downto 0) is value2;
    variable n : natural := minimum(a_value1'length, a_value2'length);
  begin
    if not std_match(a_value1(n - 1 downto 0), a_value2(n - 1 downto 0)) then
      return false;
    end if;
    return true;
  end function;
  function eq(constant value1 : in std_logic_vector;
              constant value2 : in std_logic_vector) return boolean is
    alias a_value1 : std_logic_vector(value1'length - 1 downto 0) is value1;
    alias a_value2 : std_logic_vector(value2'length - 1 downto 0) is value2;
    variable n : natural := minimum(a_value1'length, a_value2'length);
  begin
    if a_value1(n - 1 downto 0) /= a_value2(n - 1 downto 0) then
      return false;
    end if;
    return true;
  end function;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.bf_sadsc_pkg.all;
entity bf_vhdl_shaped_alias_dynamic_slice_compare is end entity;
architecture a of bf_vhdl_shaped_alias_dynamic_slice_compare is
begin
  process
    variable x : std_logic_vector(7 downto 0) := "0110-1H0";
    variable y : std_logic_vector(3 downto 0) := "1110";
    variable k : natural := 5;
  begin
    assert mv(x(k downto 0), y) report "std_match 1 fail" severity failure;
    assert not mv(x(k downto 0), "0100") report "std_match 2 fail" severity failure;
    assert not eq(x(k downto 0), y) report "equal 1 fail" severity failure;
    assert eq(x(k downto 0), "-1H0") report "equal 2 fail" severity failure;
    k := 7;
    assert not mv(x(k downto 0), "01") report "std_match 3 fail" severity failure;
    assert mv(x(k downto 2), "01") report "std_match 4 fail" severity failure;
    assert not eq(x(k downto 0), "01") report "equal 3 fail" severity failure;
    assert eq(x(k downto 2), "-1") report "equal 4 fail" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
