-- fsim: top=bf_vhdl_string_generic_bounds std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A generic of type STRING has the index range of its actual: the one a constant was declared with,
-- the one of the value a function returns, or 1 to N for a string literal (IEEE 1076-2008 6.5.6.2,
-- 5.3.2.2, 9.3.2).
package bf_vhdl_string_generic_bounds_pkg is
  function letters(first : natural) return string;
  function down(last : natural) return string;
end package;

package body bf_vhdl_string_generic_bounds_pkg is
  function letters(first : natural) return string is
    variable result : string(first to first + 2) := "xyz";
  begin
    return result;
  end function;

  function down(last : natural) return string is
    variable result : string(last + 2 downto last) := "pqr";
  begin
    return result;
  end function;
end package body;

entity bf_vhdl_string_generic_bounds_leaf is
  generic (given : string; first, last : natural; content : string);
end entity;

architecture test of bf_vhdl_string_generic_bounds_leaf is
begin
  process
    variable position : natural := 1;
  begin
    assert given'left = first and given'right = last
      report "bounds " & integer'image(given'left) & " " & integer'image(given'right) severity failure;
    assert given(first) = content(1) and given(last) = content(content'length)
      report "ends" severity failure;
    for i in given'range loop
      assert given(i) = content(position) report "element " & integer'image(i) severity failure;
      position := position + 1;
    end loop;
    assert position = content'length + 1 report "length" severity failure;
    assert given = content report "value " & given severity failure;
    wait;
  end process;
end architecture;

use work.bf_vhdl_string_generic_bounds_pkg.all;

entity bf_vhdl_string_generic_bounds is
end entity;

architecture test of bf_vhdl_string_generic_bounds is
  constant text     : string(7 to 9) := "abc";
  constant reversed : string(4 downto 1) := "wxyz";
  constant kept     : string := letters(5);
begin
  named    : entity work.bf_vhdl_string_generic_bounds_leaf generic map (text, 7, 9, "abc");
  backward : entity work.bf_vhdl_string_generic_bounds_leaf generic map (reversed, 4, 1, "wxyz");
  open_one : entity work.bf_vhdl_string_generic_bounds_leaf generic map (kept, 5, 7, "xyz");
  called   : entity work.bf_vhdl_string_generic_bounds_leaf generic map (letters(7), 7, 9, "xyz");
  falling  : entity work.bf_vhdl_string_generic_bounds_leaf generic map (down(3), 5, 3, "pqr");
  spelled  : entity work.bf_vhdl_string_generic_bounds_leaf generic map ("hello", 1, 5, "hello");
  joined   : entity work.bf_vhdl_string_generic_bounds_leaf
    generic map (letters(7) & "!", 1, 4, "xyz!");

  process
  begin
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;
