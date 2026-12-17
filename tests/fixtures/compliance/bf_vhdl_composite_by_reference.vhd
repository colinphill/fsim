-- fsim: top=bf_vhdl_composite_by_reference(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.1: array and record parameters of mode in and inout
-- may be passed by copy or by reference; fsim's native code passes a wide
-- in or inout formal by reference to the caller's variable (closure audit
-- item 1(a)). Every call's update must land in the actual: an array of
-- records with std_logic fields updated element by element over many calls
-- (a build that read the formal from a stale copy while writing the
-- caller's words lost all but the first calls' updates), an in formal read
-- many times, and a formal passed on to a nested call. (No design here
-- observes copy or reference: that would be erroneous.)
library ieee;
use ieee.std_logic_1164.all;

package bf_vhdl_composite_by_reference_pkg is
  type rec is record
    cnt  : integer;
    data : std_logic_vector(31 downto 0);
    ok   : boolean;
    name : string(1 to 20);
  end record;
  type arr_t is array (0 to 15) of rec;
  procedure touch(variable a : inout arr_t; i : in natural);
  procedure touch_twice(variable a : inout arr_t; i : in natural);
  function peek(a : arr_t; i : natural) return integer;
  function total(a : arr_t) return integer;
end package;

package body bf_vhdl_composite_by_reference_pkg is
  procedure touch(variable a : inout arr_t; i : in natural) is
  begin
    a(i).cnt := a(i).cnt + 1;
    a(i).data(i) := 'H';
  end procedure;
  -- The formal passed on by reference to another call, then updated here.
  procedure touch_twice(variable a : inout arr_t; i : in natural) is
  begin
    touch(a, i);
    a((i + 1) mod 16).cnt := a((i + 1) mod 16).cnt + 1;
  end procedure;
  function peek(a : arr_t; i : natural) return integer is
  begin
    return a(i).cnt;
  end function;
  function total(a : arr_t) return integer is
    variable s : integer := 0;
  begin
    for i in a'range loop
      s := s + a(i).cnt;
    end loop;
    return s;
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_composite_by_reference_pkg.all;

entity bf_vhdl_composite_by_reference is
end entity;

architecture sim of bf_vhdl_composite_by_reference is
begin
  process
    variable v : arr_t;
    variable s : integer := 0;
  begin
    for i in v'range loop
      v(i).cnt := 0;
      v(i).data := (others => 'U');
      v(i).ok := false;
      v(i).name := (others => ' ');
    end loop;
    for k in 1 to 4000 loop
      touch(v, k mod 16);
      s := (s + peek(v, k mod 16)) mod 65521;
    end loop;
    assert total(v) = 4000 report "touch total " & integer'image(total(v)) severity failure;
    for i in v'range loop
      assert v(i).cnt = 250 report "element " & integer'image(i) & " " & integer'image(v(i).cnt)
        severity failure;
      assert v(i).data(i) = 'H' and v(i).data((i + 1) mod 32) = 'U'
        report "element " & integer'image(i) & " data" severity failure;
    end loop;
    -- sum over k of the element's count after its update: 16 * (1 + .. + 250)
    assert s = (16 * 250 * 251 / 2) mod 65521 report "peek sum " & integer'image(s) severity failure;
    for k in 1 to 1600 loop
      touch_twice(v, k mod 16);
    end loop;
    assert total(v) = 4000 + 3200 report "touch_twice total " & integer'image(total(v)) severity failure;
    assert v(3).cnt = 250 + 200 report "touch_twice element " & integer'image(v(3).cnt) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
