-- fsim: top=bf_vhdl_element_runtime_slice_assignment(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4, 8.5, 10.6.2.1: a slice whose bounds are known only
-- when the statement runs, of an element selected by a run-time index, as
-- an assignment target (`m(i)(w - 1 downto 0) := t(i)(w - 1 downto 0)`):
-- the elements of the slice's range are replaced, the others kept; a
-- slice outside the element's index range is an error (not exercised).
-- The bounds come from a function's formals. Found in gate BF P2 (Xilinx
-- simprim init functions): with one body per subprogram the assignment
-- was rejected at elaboration.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_element_runtime_slice_assignment is
end entity;

architecture t of bf_vhdl_element_runtime_slice_assignment is
  type src_t is array (0 to 3) of std_logic_vector(7 downto 0);
  type arr_t is array (0 to 3) of std_logic_vector(7 downto 0);
  type asc_t is array (1 to 2) of bit_vector(1 to 6);

  function init(n : integer; w : integer; s : src_t) return arr_t is
    variable m : arr_t := (others => (others => 'U'));
  begin
    for i in 0 to n - 1 loop
      m(i)(w - 1 downto 0) := s(i)(w - 1 downto 0);
    end loop;
    return m;
  end function;

  function middle(lo, hi : integer) return asc_t is
    variable a : asc_t := (others => (others => '0'));
  begin
    for i in a'range loop
      a(i)(lo to hi) := (lo to hi => '1');
    end loop;
    return a;
  end function;
begin
  p : process is
    constant s : src_t := (x"A5", x"3C", x"0F", x"F0");
    variable m : arr_t;
    variable a : asc_t;
  begin
    m := init(3, 4, s);
    assert m(0) = "UUUU0101" and m(1) = "UUUU1100" and m(2) = "UUUU1111"
      and m(3) = "UUUUUUUU"
      report "FAIL init: " & to_string(m(0)) & " " & to_string(m(1)) & " "
        & to_string(m(2)) & " " & to_string(m(3)) severity failure;
    a := middle(2, 4);
    assert a(1) = "011100" and a(2) = "011100"
      report "FAIL middle: " & to_string(a(1)) & " " & to_string(a(2))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
