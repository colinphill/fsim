-- fsim: top=bf_vhdl_open_port_static_actuals std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An unconstrained port has the index range of its globally static actual: the value a function
-- returns, an expression of such values, or a constant whose own subtype is unconstrained
-- (IEEE 1076-2008 5.3.2.2, 6.5.6.3).
package bf_vhdl_open_port_static_actuals_pkg is
  function letters(first : natural) return string;
  function bits(last : natural) return bit_vector;
  function numbers(first : natural) return integer_vector;
end package;

package body bf_vhdl_open_port_static_actuals_pkg is
  function letters(first : natural) return string is
    variable result : string(first to first + 2) := "xyz";
  begin
    return result;
  end function;

  function bits(last : natural) return bit_vector is
    variable result : bit_vector(last + 2 downto last) := "110";
  begin
    return result;
  end function;

  function numbers(first : natural) return integer_vector is
    variable result : integer_vector(first to first + 2) := (7, 8, 9);
  begin
    return result;
  end function;
end package body;

entity bf_vhdl_open_port_static_actuals_leaf is
  generic (low, high : natural; text_value : string; bit_value : bit_vector; last_number : integer);
  port (text : in string; bits : in bit_vector; numbers : in integer_vector);
end entity;

architecture test of bf_vhdl_open_port_static_actuals_leaf is
begin
  process
  begin
    assert text'left = low and text'right = high report "range of the string" severity failure;
    assert text = text_value report "string " & text severity failure;
    assert bits'left = high and bits'right = low and not bits'ascending
      report "range of the vector " & integer'image(bits'left) severity failure;
    assert bits = bit_value report "vector " & to_string(bits) severity failure;
    assert numbers'left = low and numbers'right = high report "range of the numbers" severity failure;
    assert numbers(numbers'right) = last_number report "numbers" severity failure;
    wait;
  end process;
end architecture;

use work.bf_vhdl_open_port_static_actuals_pkg.all;

entity bf_vhdl_open_port_static_actuals is
end entity;

architecture test of bf_vhdl_open_port_static_actuals is
  constant text : string := letters(5);
  constant vector : bit_vector := bits(5);
  constant list : integer_vector := numbers(5);
begin
  called : entity work.bf_vhdl_open_port_static_actuals_leaf
    generic map (4, 6, "xyz", "110", 9)
    port map (letters(4), bits(4), numbers(4));

  named : entity work.bf_vhdl_open_port_static_actuals_leaf
    generic map (5, 7, "xyz", "110", 9)
    port map (text, vector, list);

  computed : entity work.bf_vhdl_open_port_static_actuals_leaf
    generic map (4, 6, "xyz", "010", 9)
    port map (letters(4), bits(4) and "011", numbers(4));

  process
  begin
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;
