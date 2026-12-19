-- fsim: top=bf_vhdl_call_result_relations(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.1, 9.2.3: the result of a function whose return type
-- is unconstrained has the bounds of the value it returns, and a
-- predefined relation compares it with the other operand as it is: arrays
-- of different lengths are unequal, with no error, and order
-- lexicographically, a proper prefix before the longer array. The calls
-- here return values of a length only their actuals give, on either side
-- of =, /=, <, <=, > and >=, against slices with run-time bounds, values
-- of static length and other calls, in a process and in a function body,
-- for STD_LOGIC_VECTOR, BIT_VECTOR and INTEGER_VECTOR results
-- (KF-1219-3: such a call took a guessed width, a false length error).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_call_result_relations is
end entity;

architecture sim of bf_vhdl_call_result_relations is
  function part(v : std_logic_vector; lo, hi : natural) return std_logic_vector is
    variable r : std_logic_vector(1 to hi - lo + 1);
  begin
    r := v(v'left + lo to v'left + hi);
    return r;
  end function;

  function bits(n, len : natural) return bit_vector is
    variable r : bit_vector(len - 1 downto 0);
    variable k : natural := n;
  begin
    for i in 0 to len - 1 loop
      r(i) := bit'val(k mod 2);
      k := k / 2;
    end loop;
    return r;
  end function;

  function ints(first, len : integer) return integer_vector is
    variable r : integer_vector(0 to len - 1);
  begin
    for i in r'range loop
      r(i) := first + i;
    end loop;
    return r;
  end function;

  -- Relations in a function body.
  function same_part(v : std_logic_vector; lo, hi : natural;
                     w : std_logic_vector) return boolean is
  begin
    return part(v, lo, hi) = w;
  end function;

  function before(a, b : natural; len_a, len_b : natural) return boolean is
  begin
    return bits(a, len_a) < bits(b, len_b);
  end function;
begin
  process
    variable u : std_logic_vector(0 to 9) := "01XZUWLH-0";
    variable n : natural := 0;
  begin
    for lo in 0 to 9 loop
      for len in 1 to 10 loop
        exit when len > 10 - lo;
        -- The call on either side, against a slice with run-time bounds.
        assert part(u, lo, lo + len - 1) = u(lo to lo + len - 1)
          report "part = slice " & integer'image(lo) & " " & integer'image(len)
          severity failure;
        assert u(lo to lo + len - 1) = part(u, lo, lo + len - 1)
          report "slice = part" severity failure;
        assert not (part(u, lo, lo + len - 1) /= u(lo to lo + len - 1))
          report "part /= slice" severity failure;
        -- Against a value of static length: equal only at length 2.
        if part(u, lo, lo + len - 1) = "01" then
          n := n + 1;
        end if;
        if "01" /= part(u, lo, lo + len - 1) then
          n := n + 100;
        end if;
        -- Two calls of different lengths are unequal.
        assert part(u, lo, lo + len - 1) /= part(u, 0, 10 - 1) or len = 10
          report "part /= part" severity failure;
        assert same_part(u, lo, lo + len - 1, u(lo to lo + len - 1))
          report "same_part" severity failure;
      end loop;
    end loop;
    -- "01" is u(0 to 1) only; 54 other (lo, len) pairs.
    assert n = 1 + 100 * 54 report "count " & integer'image(n) severity failure;
    -- Orderings: lexicographic, a proper prefix first.
    assert bits(2, 3) < bits(3, 3) report "010 < 011" severity failure;
    assert bits(1, 2) < bits(2, 3) report "01 < 010" severity failure;
    assert not (bits(2, 3) < bits(1, 2)) report "not 010 < 01" severity failure;
    assert bits(2, 3) > bits(1, 2) report "010 > 01" severity failure;
    assert bits(5, 3) >= bits(5, 3) report "101 >= 101" severity failure;
    assert bits(5, 3) <= "110" report "101 <= 110" severity failure;
    assert "11" > bits(5, 3) report "11 > 101" severity failure;
    assert "1" < bits(5, 3) report "1 < 101 (prefix)" severity failure;
    assert before(1, 2, 2, 3) and not before(2, 1, 3, 2) report "before" severity failure;
    -- INTEGER_VECTOR results.
    assert ints(3, 4) = (3, 4, 5, 6) report "ints =" severity failure;
    assert ints(3, 4) /= ints(3, 3) report "ints /= shorter" severity failure;
    assert ints(3, 3) < ints(3, 4) report "ints prefix <" severity failure;
    assert ints(4, 1) > ints(3, 4) report "ints >" severity failure;
    -- Controls: a STRING result and two slices.
    assert integer'image(42) & "" = "42" report "string control" severity failure;
    assert u(2 to 4) = u(2 to 4) report "slice control" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
