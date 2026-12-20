-- SPDX-License-Identifier: Apache-2.0
-- fsim: top=bf_vhdl_attribute_first_dimension std=2008
-- The dimension of an array attribute is 1 when it is left out, so A'LENGTH(1)
-- is A'LENGTH (IEEE 1076-2008 16.2.3), also where only run time gives the
-- array's bounds.

entity bf_vhdl_attribute_first_dimension is
end entity;

architecture test of bf_vhdl_attribute_first_dimension is
  type matrix is array (natural range <>, natural range <>) of bit;

  function letters(first : natural) return string is
    variable result : string(first to first + 2) := "abc";
  begin
    return result;
  end function;

  procedure check(s : string; first, size : natural) is
    variable count : natural := 0;
  begin
    assert s'length(1) = size and s'left(1) = first and s'right(1) = first + size - 1
      and s'low(1) = first and s'high(1) = first + size - 1 and s'ascending(1)
      report "bounds of the string" severity failure;
    assert integer'image(s'length(1)) = integer'image(size)
      report "image of the length" severity failure;
    for i in s'range(1) loop
      count := count + (i - first + 1) * (character'pos(s(i)) - character'pos('a') + 1);
    end loop;
    assert count = 14 report "forward " & integer'image(count) severity failure;
    count := 0;
    for i in s'reverse_range(1) loop
      count := count * 10 + character'pos(s(i)) - character'pos('a') + 1;
    end loop;
    assert count = 321 report "backward " & integer'image(count) severity failure;
  end procedure;

  procedure check(m : matrix) is
  begin
    assert m'length(1) = 2 and m'length(2) = 3 and m'left(2) = 5 and m'right(1) = 1
      and m'length = 2
      report "bounds of the matrix" severity failure;
  end procedure;

  signal bits : bit_vector(7 downto 2);
begin
  process
    variable first : natural := 1;
    variable cells : matrix(0 to 1, 5 to 7);
  begin
    wait for 1 ns;
    for i in 1 to 3 loop
      check(letters(first), first, 3);
      first := first + 4;
    end loop;
    check("abc", 1, 3);
    check(cells);
    assert bits'left(1) = 7 and bits'right(1) = 2 and bits'length(1) = 6
      and not bits'ascending(1) report "bounds of the signal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
