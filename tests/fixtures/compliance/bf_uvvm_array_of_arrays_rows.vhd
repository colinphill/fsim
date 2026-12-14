-- fsim: top=bf_uvvm_array_of_arrays_rows(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.3.2.2, 8.4, 8.5, 10.10: an element (row) of an array of
-- unconstrained arrays whose bounds are known only at run time can be
-- sliced, and a loop can range over it. UVVM's BFMs convert a
-- `t_slv_array` held by an access value (`v_data_array_ptr.all`) with
-- `data(i)(7 downto 0)` and `for j in data(i)'range`; fsim failed to lower
-- or ran the slice outside the row's range.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1 stops with a kernel
-- FATAL_ERROR ("exceptional condition") on it.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package bf_uvvm_array_of_arrays_rows_pkg is
  type t_slv_array is array (natural range <>) of std_logic_vector;
  type t_slv_array_ptr is access t_slv_array;
  type t_byte_array is array (natural range <>) of std_logic_vector(7 downto 0);
  function to_bytes(constant data : in t_slv_array) return t_byte_array;
  function ones(constant data : in t_slv_array) return natural;
  procedure fill(variable data_array : inout t_slv_array; variable n : out natural);
end package;

package body bf_uvvm_array_of_arrays_rows_pkg is
  function to_bytes(constant data : in t_slv_array) return t_byte_array is
    variable r : t_byte_array(0 to data'length - 1);
  begin
    for i in data'range loop
      r(i - data'low) := data(i)(7 downto 0);
    end loop;
    return r;
  end function;

  function ones(constant data : in t_slv_array) return natural is
    variable n : natural := 0;
  begin
    for i in data'range loop
      for j in data(i)'range loop
        if data(i)(j) = '1' then
          n := n + 1;
        end if;
      end loop;
    end loop;
    return n;
  end function;

  procedure fill(variable data_array : inout t_slv_array; variable n : out natural) is
    variable bytes : t_byte_array(0 to data_array'length - 1);
  begin
    for i in data_array'range loop
      data_array(i) := std_logic_vector(to_unsigned(16#A0# + i, data_array(i)'length));
    end loop;
    bytes := to_bytes(data_array);
    n := to_integer(unsigned(bytes(bytes'high))) + 1000 * ones(data_array);
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_array_of_arrays_rows_pkg.all;

entity bf_uvvm_array_of_arrays_rows is
end entity;

architecture test of bf_uvvm_array_of_arrays_rows is
begin
  process
    variable p      : t_slv_array_ptr;
    variable n      : natural;
    variable len, w : natural;
  begin
    len := 3;
    w := 12;
    p := new t_slv_array(0 to len - 1)(w - 1 downto 0);
    fill(p.all, n);
    assert p(1) = x"0A1" report "FAIL p(1)" severity failure;
    -- A0, A1, A2: 2 + 3 + 3 ones
    assert n = 16#A2# + 8000 report "FAIL n=" & integer'image(n)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
