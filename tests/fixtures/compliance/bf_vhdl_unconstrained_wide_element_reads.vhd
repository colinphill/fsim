-- fsim: top=bf_vhdl_unconstrained_wide_element_reads(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.1, 5.3.2.2, 8.4: a subprogram with an unconstrained
-- array formal reads elements of its actual by index, the formal taking
-- the actual's index range: arrays of 32-bit integers and of records with
-- std_logic fields, of more than 64 elements, ascending and descending,
-- with ranges that do not start at 0. fsim passes such an actual to a copy
-- of the subprogram for its shape as a packed value and reads an element as
-- a part of it (closure audit item 1(b)); the values must be the element
-- reads of the actual.
library ieee;
use ieee.std_logic_1164.all;

package bf_vhdl_unconstrained_wide_element_reads_pkg is
  type int_arr is array (natural range <>) of integer;
  type rec_t is record
    a : integer;
    s : string(1 to 4);
    v : std_logic_vector(15 downto 0);
  end record;
  type rec_arr is array (integer range <>) of rec_t;
  function sum_int(a : int_arr) return integer;
  function pick_int(a : int_arr; i : natural) return integer;
  function sum_rec(a : rec_arr) return integer;
  function pick_rec(a : rec_arr; i : integer) return rec_t;
  function weak_count(a : rec_arr) return natural;
end package;

package body bf_vhdl_unconstrained_wide_element_reads_pkg is
  function sum_int(a : int_arr) return integer is
    variable t : integer := 0;
  begin
    for i in a'range loop
      t := t + a(i) * (i mod 7 + 1);
    end loop;
    return t;
  end function;
  function pick_int(a : int_arr; i : natural) return integer is
  begin
    return a(i);
  end function;
  function sum_rec(a : rec_arr) return integer is
    variable t : integer := 0;
  begin
    for i in a'range loop
      t := t + a(i).a;
    end loop;
    return t;
  end function;
  function pick_rec(a : rec_arr; i : integer) return rec_t is
  begin
    return a(i);
  end function;
  function weak_count(a : rec_arr) return natural is
    variable n : natural := 0;
    variable e : rec_t;
  begin
    for i in a'range loop
      e := a(i);
      if e.v(3) = 'H' or e.v(3) = 'W' then
        n := n + 1;
      end if;
    end loop;
    return n;
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_unconstrained_wide_element_reads_pkg.all;

entity bf_vhdl_unconstrained_wide_element_reads is
end entity;

architecture sim of bf_vhdl_unconstrained_wide_element_reads is
begin
  process
    variable ia : int_arr(5 to 204);
    variable ra : rec_arr(100 downto -99);
    variable expect : integer;
    variable e : rec_t;
  begin
    for i in ia'range loop
      ia(i) := i * 3 - 100;
    end loop;
    for i in ra'range loop
      ra(i).a := i;
      ra(i).s := "ab" & character'val(65 + abs i mod 26) & 'z';
      ra(i).v := (others => '0');
      if i mod 3 = 0 then
        ra(i).v(3) := 'H';
      elsif i mod 3 = 1 then
        ra(i).v(3) := 'W';
      end if;
    end loop;
    for k in 1 to 300 loop
      expect := 0;
      for i in ia'range loop
        expect := expect + ia(i) * (i mod 7 + 1);
      end loop;
      assert sum_int(ia) = expect report "sum_int " & integer'image(sum_int(ia)) severity failure;
      assert pick_int(ia, 5) = -85 and pick_int(ia, 204) = 512 and pick_int(ia, 100) = 200
        report "pick_int" severity failure;
      assert sum_rec(ra) = 100 report "sum_rec " & integer'image(sum_rec(ra)) severity failure;
      e := pick_rec(ra, -99);
      assert e.a = -99 and e.s = "abVz" and e.v(3) = 'H' report "pick_rec -99" severity failure;
      e := pick_rec(ra, 100);
      assert e.a = 100 and e.s = "abWz" and e.v(3) = 'W' report "pick_rec 100" severity failure;
      e := pick_rec(ra, 0);
      assert e.a = 0 and e.s = "abAz" and e.v(3) = 'H' report "pick_rec 0" severity failure;
      assert weak_count(ra) = 134 report "weak_count " & integer'image(weak_count(ra)) severity failure;
      ia(5 + k mod 200) := ia(5 + k mod 200) + 1;
      ia(5 + k mod 200) := ia(5 + k mod 200) - 1;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;
