-- fsim: top=bf_uvvm_runtime_bounds_whole_actual_and_element_slice(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.2, 8.5, 10.6.2.1: variables whose index ranges are
-- known only when the subprogram runs (bounds from a variable), the UVVM
-- uart_bfm_pkg uart_expect shape. A whole such variable is the actual of an
-- unconstrained out or inout formal, which takes its bounds and gives the
-- value back. A slice, of static or run-time bounds, of an element of an
-- array of such bounds is assigned a value of static length or one of
-- run-time length; so is a slice of an element of an array an access value
-- designates. Elements are matched by position; the rest of each element
-- keeps its value.
-- nvc 1.23.1 PASS. Vivado xsim 2025.2.1 stops at the slice of the
-- designated array's element ("Slice range direction downto does not match
-- prefix slice direction to": it takes the array's direction, not the
-- element's, 8.5); without that line its results match.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_runtime_bounds_whole_actual_and_element_slice is
end entity;

architecture t of bf_uvvm_runtime_bounds_whole_actual_and_element_slice is
  type t_fifo is array (natural range <>) of std_logic_vector(7 downto 0);
  type t_fifo_ptr is access t_fifo;

  procedure receive(variable data_value : out std_logic_vector) is
  begin
    data_value := (data_value'range => 'X');
    for i in data_value'range loop
      data_value(i) := '1' when i mod 2 = 0 else '0';
    end loop;
  end procedure;

  procedure flip(variable data_value : inout std_logic_vector) is
  begin
    for i in data_value'range loop
      data_value(i) := not data_value(i);
    end loop;
  end procedure;

  procedure expect(constant entries, bits : in natural; variable r : out string) is
    variable v_entries : natural := entries;
    variable v_bits : natural := bits;
    variable v_data : std_logic_vector(v_bits - 1 downto 0);
    variable v_fifo : t_fifo(0 to v_entries - 1) := (others => (others => '0'));
    variable v_heap : t_fifo_ptr := new t_fifo'(0 to 2 => x"00");
    variable idx : natural := 1;
    variable two : natural := 2;
  begin
    receive(v_data);
    v_fifo(idx)(v_data'length - 1 downto 0) := v_data;
    flip(v_data);
    v_fifo(idx + 1)(v_bits + 1 downto 2) := v_data;
    v_fifo(0)(7 downto 4) := "1001";
    v_fifo(0)(two - 1 downto 0) := "11";
    v_heap(idx)(v_bits - 1 downto 0) := v_data;
    r := to_string(v_data) & ":" & to_string(v_fifo(0)) & to_string(v_fifo(1))
         & to_string(v_fifo(2)) & ":" & to_string(v_heap(1));
    deallocate(v_heap);
  end procedure;
begin
  process
    variable r5 : string(1 to 5 + 1 + 24 + 1 + 8);
    variable r3 : string(1 to 3 + 1 + 24 + 1 + 8);
  begin
    expect(3, 5, r5);
    assert r5 = "01010:100100110001010100101000:00001010"
      report "FAIL five: " & r5 severity failure;
    expect(4, 3, r3);
    assert r3 = "010:100100110000010100001000:00000010"
      report "FAIL three: " & r3 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
