-- fsim: top=bf_vhdl_function_composite_logic_result_values(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A function returning an array of STD_LOGIC_VECTOR, or a record of
-- STD_ULOGIC elements, returns its value (IEEE 1076-2008 4.2.1, 10.13):
-- all nine STD_ULOGIC values survive the call and the assignment of its
-- result, as they do a copy of a variable.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_function_composite_logic_result_values is
end entity;

architecture sim of bf_vhdl_function_composite_logic_result_values is
  subtype e4 is std_logic_vector(3 downto 0);
  type sv is array (natural range <>) of e4;
  type rec is record
    a : std_ulogic;
    b : e4;
  end record;
  function mk(n : natural; v : e4) return sv is
    variable r : sv(0 to n - 1);
  begin
    for i in r'range loop r(i) := v; end loop;
    return r;
  end function;
  function mks(v : e4) return sv is
    variable r : sv(0 to 2);
  begin
    for i in r'range loop r(i) := v; end loop;
    return r;
  end function;
  function id(x : sv) return sv is begin return x; end function;
  function mr(a : std_ulogic; b : e4) return rec is begin return (a, b); end function;
begin
  process
    variable w, c1, c2, c3 : sv(2 to 4);
    variable u : sv(0 to 2);
    variable r : rec;
    variable h : e4 := "UXLH";
  begin
    w := (others => h);
    c1 := mk(3, h);
    c2 := mks("ZW-0");
    c3 := id(w);
    u := mk(3, "HLWZ");
    r := mr('W', "-UXL");
    assert to_string(c1(3)) = "UXLH" report "mk: " & to_string(c1(3)) severity failure;
    assert to_string(c2(4)) = "ZW-0" report "mks: " & to_string(c2(4)) severity failure;
    assert to_string(c3(2)) = "UXLH" report "id: " & to_string(c3(2)) severity failure;
    assert to_string(u(2)) = "HLWZ" report "same range: " & to_string(u(2)) severity failure;
    assert r.a = 'W' and to_string(r.b) = "-UXL"
      report "record: " & std_ulogic'image(r.a) & to_string(r.b) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
