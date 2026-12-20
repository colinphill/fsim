-- SPDX-License-Identifier: Apache-2.0
-- fsim: top=bf_vhdl_open_port_computed_actuals std=2008
-- An unconstrained input port associated with an operator on the result of a
-- function (IEEE 1076-2008 6.5.6.3): the port has the index range of the
-- value the operator gives (9.2.2, 9.2.5).
package bf_vhdl_open_port_computed_actuals_pkg is
  function letters(first : natural) return string;
  function bits(last : natural) return bit_vector;
end package;

package body bf_vhdl_open_port_computed_actuals_pkg is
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
end package body;

entity bf_vhdl_open_port_computed_actuals_leaf is
  generic (
    text_left, text_right, bits_left, bits_right : integer;
    text_value : string;
    bit_value : bit_vector);
  port (text : in string; bits : in bit_vector);
end entity;

architecture rtl of bf_vhdl_open_port_computed_actuals_leaf is
begin
  process
  begin
    wait for 1 ns;
    assert text'left = text_left and text'right = text_right
      report "range of the text " & integer'image(text'left) & " "
        & integer'image(text'right) severity failure;
    assert text = text_value report "text " & text severity failure;
    assert bits'left = bits_left and bits'right = bits_right
      report "range of the vector " & integer'image(bits'left) & " "
        & integer'image(bits'right) severity failure;
    assert bits = bit_value report "vector " & to_string(bits) severity failure;
    wait;
  end process;
end architecture;

use work.bf_vhdl_open_port_computed_actuals_pkg.all;

entity bf_vhdl_open_port_computed_actuals is end entity;

architecture test of bf_vhdl_open_port_computed_actuals is
  constant joined : string := letters(4) & "q";
begin
  concatenated : entity work.bf_vhdl_open_port_computed_actuals_leaf
    generic map (1, 4, 0, 3, "xyzq", "1101")
    port map (letters(4) & "q", bits(4) & '1');

  masked : entity work.bf_vhdl_open_port_computed_actuals_leaf
    generic map (1, 4, 6, 4, "xyzq", "010")
    port map (joined, bits(4) and "011");

  inverted : entity work.bf_vhdl_open_port_computed_actuals_leaf
    generic map (4, 6, 6, 4, "xyz", "001")
    port map (letters(4), not bits(4));

  process
  begin
    wait for 2 ns;
    report "PASS";
    wait;
  end process;
end architecture;
