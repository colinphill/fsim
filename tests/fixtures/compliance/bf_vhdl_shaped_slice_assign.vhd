-- fsim: top=bf_vhdl_shaped_slice_assign(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2 (object aliases), 8.5 (slice names), 10.6.2.1
-- (array assignment): a subprogram that aliases its unconstrained formal
-- with a range of its own, slices the alias with bounds computed at run
-- time and assigns whole arrays gets the elements of the actual in order,
-- all nine STD_ULOGIC values kept, whatever the directions and bounds.
-- fsim runs these slices and assignments on its own arrays (closure audit
-- item 8); this checks slices of 1 to 70 elements, ascending and
-- descending formals and aliases, actuals with nonzero bounds, and the
-- hex formatting a testbench does.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_shaped_slice_assign is
end entity;

architecture sim of bf_vhdl_shaped_slice_assign is
  function hex(v : std_logic_vector) return string is
    constant n : natural := v'length / 4;
    variable r : string(1 to n);
    variable nib : unsigned(3 downto 0);
    alias a : std_logic_vector(v'length - 1 downto 0) is v;
    constant digits : string(1 to 16) := "0123456789ABCDEF";
  begin
    for i in 0 to n - 1 loop
      nib := unsigned(a(4 * i + 3 downto 4 * i));
      if is_x(std_logic_vector(nib)) then
        r(n - i) := 'X';
      else
        r(n - i) := digits(to_integer(nib) + 1);
      end if;
    end loop;
    return r;
  end function;

  -- Element k of v counted from the left, through a descending alias.
  function nth_down(v : std_logic_vector; k : natural) return std_logic is
    alias a : std_logic_vector(v'length - 1 downto 0) is v;
    variable s : std_logic_vector(0 downto 0);
  begin
    s := a(v'length - 1 - k downto v'length - 1 - k);
    return s(0);
  end function;

  -- Elements lo to hi counted from the left, through an ascending alias,
  -- copied with a whole-array assignment.
  function part_up(v : std_logic_vector; lo, hi : natural) return std_logic_vector is
    alias a : std_logic_vector(1 to v'length) is v;
    variable r : std_logic_vector(1 to hi - lo + 1);
  begin
    r := a(lo + 1 to hi + 1);
    return r;
  end function;

  -- The same through a descending alias.
  function part_down(v : std_logic_vector; lo, hi : natural) return std_logic_vector is
    alias a : std_logic_vector(v'length - 1 downto 0) is v;
    variable r : std_logic_vector(hi - lo downto 0);
  begin
    r := a(v'length - 1 - lo downto v'length - 1 - hi);
    return r;
  end function;

  -- Equal elements, compared through unconstrained formals.
  function same(l, r : std_logic_vector) return boolean is
  begin
    return l = r;
  end function;

  function img(s : std_logic_vector) return string is
    variable r : string(1 to s'length);
    variable n : positive := 1;
  begin
    for k in s'range loop
      r(n) := std_logic'image(s(k))(2);
      n := n + 1;
    end loop;
    return r;
  end function;
begin
  process
    variable d : std_logic_vector(31 downto 0);
    variable w : std_logic_vector(70 downto 0);
    variable u : std_logic_vector(5 to 74);
    variable t : natural := 0;
  begin
    -- Formatting, many times over.
    for i in 1 to 3000 loop
      d := std_logic_vector(to_unsigned(i * 7919, 32));
      assert hex(d) = to_hstring(d) report "hex " & hex(d) & " " & to_hstring(d)
        severity failure;
      t := t + character'pos(hex(d)(8));
    end loop;
    assert t = 174428 report "count " & integer'image(t) severity failure;
    d(13 downto 10) := "U-WZ";
    assert hex(d) = to_hstring(d) report "hex with X " & hex(d) severity failure;
    -- Every value, every element.
    for k in 0 to 70 loop
      w(k) := std_logic'val((k * 5) mod 9);
    end loop;
    for k in 5 to 74 loop
      u(k) := std_logic'val((k * 2) mod 9);
    end loop;
    for k in 0 to 70 loop
      assert nth_down(w, k) = w(70 - k) report "nth_down " & integer'image(k) severity failure;
    end loop;
    for k in 0 to 69 loop
      assert nth_down(u, k) = u(5 + k) report "nth_down u " & integer'image(k) severity failure;
    end loop;
    for lo in 0 to 69 loop
      for len in 1 to 70 loop
        exit when len > 70 - lo;
        assert same(part_up(u, lo, lo + len - 1), u(5 + lo to 5 + lo + len - 1))
          report "part_up " & integer'image(lo) & " " & integer'image(len) & " "
            & img(part_up(u, lo, lo + len - 1)) severity failure;
        assert same(part_down(w, lo, lo + len - 1), w(70 - lo downto 70 - lo - len + 1))
          report "part_down " & integer'image(lo) & " " & integer'image(len) & " "
            & img(part_down(w, lo, lo + len - 1)) severity failure;
      end loop;
    end loop;
    -- A null slice (its bounds against the range's direction) and the
    -- assignment of it: no elements, and no error.
    for lo in 1 to 20 loop
      assert part_up(u, lo, lo - 1)'length = 0 report "null part_up" severity failure;
      assert part_down(w, lo, lo - 1)'length = 0 report "null part_down" severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;
