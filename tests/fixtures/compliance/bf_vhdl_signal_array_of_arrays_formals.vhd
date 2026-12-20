-- fsim: top=bf_vhdl_signal_array_of_arrays_formals std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Signal formals whose type is an unconstrained array of unconstrained arrays (IEEE 1076-2008
-- 4.2.2.3, 5.3.2.2): both index ranges are the actual's, also where an element is passed on to
-- a function with an unconstrained formal, and for actuals of different shapes.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_vhdl_signal_array_of_arrays_formals is end entity;
architecture test of bf_vhdl_signal_array_of_arrays_formals is
  type rows is array (natural range <>) of unsigned;
  function text(value : std_logic_vector) return string is
  begin
    return to_string(value);
  end function;
  function text(value : unsigned) return string is
  begin
    return text(std_logic_vector(value)) & ":" & integer'image(value'left);
  end function;
  function second(value : rows) return string is
  begin
    return text(value(value'low + 1)) & "/" & integer'image(value'length);
  end function;
  procedure check(signal source : in rows; expected : in string) is
  begin
    assert second(source) = expected
      report second(source) & " expected " & expected severity error;
    assert source(source'low)'length = source'element'length
      report "element length" severity error;
  end procedure;
  signal narrow : rows(0 to 1)(3 downto 0) := (x"1", x"3");
  signal wide : rows(2 to 4)(0 to 7) := (x"0F", x"A5", x"C3");
begin
  process is
  begin
    check(narrow, "0011:3/2");
    check(wide, "10100101:0/3");
    wide(3) <= x"5A";
    narrow <= (x"7", x"8");
    wait for 1 ns;
    check(narrow, "1000:3/2");
    check(wide, "01011010:0/3");
    report "PASS";
    wait;
  end process;
end architecture;
