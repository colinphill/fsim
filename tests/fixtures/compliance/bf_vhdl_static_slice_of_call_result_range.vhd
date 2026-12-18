-- fsim: top=bf_vhdl_static_slice_of_call_result_range(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
--
-- A slice with static bounds of a function's result: the result has the
-- index range of the value its function returns (IEEE 1076-2008 4.2.1),
-- which only its evaluation gives; the slice's bounds lie in that range
-- (8.5), not in 0 to its length - 1.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_static_slice_of_call_result_range is
end entity;

architecture sim of bf_vhdl_static_slice_of_call_result_range is
  function mkb(l, r : integer) return bit_vector is
    variable a : bit_vector(l downto r) := (others => '1');
  begin
    a(r) := '0';
    return a;
  end function;

  function mku(l, r : integer) return bit_vector is
    variable a : bit_vector(l to r) := (others => '1');
  begin
    a(r) := '0';
    return a;
  end function;

  function idl(v : std_logic_vector) return std_logic_vector is
  begin
    return v;
  end function;

  function mki(l, r : integer) return integer_vector is
    variable a : integer_vector(l to r);
  begin
    for i in a'range loop
      a(i) := i * 10;
    end loop;
    return a;
  end function;

  function rb(v : bit_vector) return string is
  begin
    return integer'image(v'left) & "," & integer'image(v'right) & ":" & to_string(v);
  end function;

  function rl(v : std_logic_vector) return string is
  begin
    return integer'image(v'left) & "," & integer'image(v'right) & ":" & to_string(v);
  end function;

  function ri(v : integer_vector) return string is
  begin
    return integer'image(v'left) & "," & integer'image(v'right) & ":"
      & integer'image(v(v'left)) & "." & integer'image(v(v'right));
  end function;

  procedure check(tag, got, want : string; ok : inout boolean) is
  begin
    if got /= want then
      report tag & ": got " & got & ", want " & want severity error;
      ok := false;
    end if;
  end procedure;
begin
  process
    variable ok : boolean := true;
    variable vl : std_logic_vector(11 downto 8) := "10HZ";
    variable t3 : bit_vector(2 downto 0);
    variable u3 : bit_vector(0 to 2);
    variable tl : std_logic_vector(1 downto 0);
    variable i2 : integer_vector(1 to 2);
  begin
    check("mkb(7, 2)(5 downto 3)", rb(mkb(7, 2)(5 downto 3)), "5,3:111", ok);
    check("mkb(7, 2)(4 downto 2)", rb(mkb(7, 2)(4 downto 2)), "4,2:110", ok);
    check("mku(3, 9)(7 to 9)", rb(mku(3, 9)(7 to 9)), "7,9:110", ok);
    check("idl(vl)(10 downto 9)", rl(idl(vl)(10 downto 9)), "10,9:0H", ok);
    check("mki(4, 8)(5 to 6)", ri(mki(4, 8)(5 to 6)), "5,6:50.60", ok);
    t3 := mkb(7, 2)(4 downto 2);
    check("t3", to_string(t3), "110", ok);
    u3 := mku(3, 9)(7 to 9);
    check("u3", to_string(u3), "110", ok);
    tl := idl(vl)(9 downto 8);
    check("tl", to_string(tl), "HZ", ok);
    i2 := mki(4, 8)(7 to 8);
    check("i2", integer'image(i2(1)) & "." & integer'image(i2(2)), "70.80", ok);
    if mkb(7, 2)(3 downto 2) /= "10" then
      report "mkb(7, 2)(3 downto 2) /= 10" severity error;
      ok := false;
    end if;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
