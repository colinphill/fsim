-- fsim: top=be_r5_vhdl_subtype_alias_variable_view(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2: an alias of a variable through a subtype indication
-- has the subtype's index range over the variable's elements, matched by
-- position, and stays a view of the variable: a slice, element or whole
-- write through the alias writes the variable, and a write of the variable
-- is seen through the alias. The variable here is an unconstrained inout
-- formal whose bounds come from a slice actual known only at run time
-- (simprim X_RAMB prcd_write_ram, gate BE R5).
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_subtype_alias_variable_view is
end entity;
architecture a of be_r5_vhdl_subtype_alias_variable_view is
  procedure wr (variable m : inout std_logic_vector;
                constant d : in std_logic_vector) is
    alias md : std_logic_vector(m'length - 1 downto 0) is m;
    alias mu : std_logic_vector(0 to m'length - 1) is m;
  begin
    md(1 downto 0) := d;
    assert mu(m'length - 2 to m'length - 1) = d
      report "FAIL ascending view after slice write" severity failure;
    mu(0) := '1';
    assert md(m'length - 1) = '1' and m(m'left) = '1'
      report "FAIL element write through ascending view" severity failure;
    m(m'right) := 'Z';
    assert md(0) = 'Z' and mu(m'length - 1) = 'Z'
      report "FAIL variable write not seen through views" severity failure;
  end procedure;
begin
  process
    variable x : std_logic_vector(7 downto 0) := (others => '0');
    variable y : std_logic_vector(0 to 7) := (others => '0');
    variable k : integer := 2;
  begin
    wr(x(k + 3 downto k), "10");
    assert x = "00101Z00" report "FAIL descending actual: " & to_string(x)
      severity failure;
    wr(y(k to k + 3), "01");
    assert y = "00100Z00" report "FAIL ascending actual: " & to_string(y)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
