-- fsim: top=bf_vhdl_local_row_ranges std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A local array of arrays takes the range, and the direction, of a formal and of its rows (IEEE 1076-2008 5.3.2.2,
-- 6.4.2.4, 16.2.3).
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_local_row_ranges is end entity;
architecture sim of bf_vhdl_local_row_ranges is
  type rows is array (natural range <>) of std_logic_vector;
  procedure check(e : in rows; descending_array, descending_row : in boolean) is
    variable a : rows(e'range)(e(e'low)'range);
    variable b : rows(0 to 1)(e(e'low)'reverse_range);
    variable c : rows(e'reverse_range)(e'element'range);
    variable d : rows(e'range)(7 downto 0);
    variable s : std_logic_vector(e(e'low)'range);
  begin
    assert a'ascending /= descending_array and a(a'low)'ascending /= descending_row severity failure;
    assert b(0)'ascending = descending_row severity failure;
    assert c'ascending = descending_array and c(c'low)'ascending /= descending_row severity failure;
    assert s'ascending /= descending_row severity failure;
    assert a'left = e'left and a(a'low)'left = e(e'low)'left and a(a'low)'right = e(e'low)'right severity failure;
    for i in e'range loop
      a(i) := not e(i);
    end loop;
    d := a;
    s := (others => '1');
    for i in e'range loop
      assert a(i) = not e(i) and d(i) = not e(i) severity failure;
      for j in e(i)'range loop
        assert a(i)(j) = not e(i)(j) severity failure;
      end loop;
    end loop;
    a(a'low) := (others => '0');
    assert a(a'low) = x"00" and s = x"ff" severity failure;
  end procedure;
  function slice_rows(n : natural) return rows is
    variable result : rows(n downto 1)(n + 4 downto n - 3) := (others => x"5a");
  begin
    return result;
  end function;
begin
  process
    constant up : rows(0 to 1)(0 to 7) := (x"03", x"05");
    constant down : rows(4 downto 3)(7 downto 0) := (x"13", x"a5");
    constant mixed : rows(0 to 1)(9 downto 2) := (x"71", x"0f");
  begin
    check(up, false, false);
    check(down, true, true);
    check(mixed, false, true);
    check((x"03", x"05"), false, false);
    check(slice_rows(3), true, true);
    report "PASS";
    wait;
  end process;
end architecture;
