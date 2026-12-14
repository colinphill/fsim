-- fsim: top=bf_uvvm_array_of_arrays_runtime(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.3.2.2, 8.5, 9.3.7: an array of unconstrained arrays may
-- be allocated with an element constraint whose bounds are known only at
-- run time, and sliced with run-time bounds, the slice keeping the
-- element's index range. UVVM avalon_st_vvc writes
-- `new t_slv_array(0 to n-1)(w-1 downto 0)`; axistream_vvc passes
-- `v_cmd.data_array(0 to n-1)` to a BFM procedure's `t_slv_array` formal;
-- fsim failed to lower both (FSIM-ELAB-HIR-001).
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1 stops with a kernel
-- FATAL_ERROR ("exceptional condition") on it.
library ieee;
use ieee.std_logic_1164.all;

package bf_uvvm_array_of_arrays_runtime_pkg is
  type t_slv_array is array (natural range <>) of std_logic_vector;
  type t_slv_array_ptr is access t_slv_array;
  type t_cmd is record
    data_array        : t_slv_array(0 to 7)(31 downto 0);
    data_array_length : natural;
    word_size         : natural;
  end record;
  procedure transmit(constant data : in t_slv_array; variable shape : out natural;
                     variable last : out std_logic_vector(31 downto 0));
end package;

package body bf_uvvm_array_of_arrays_runtime_pkg is
  procedure transmit(constant data : in t_slv_array; variable shape : out natural;
                     variable last : out std_logic_vector(31 downto 0)) is
  begin
    shape := data'left * 10000 + data'right * 1000 + data'length * 100
      + data(data'low)'length;
    last := data(data'high);
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_array_of_arrays_runtime_pkg.all;

entity bf_uvvm_array_of_arrays_runtime is
end entity;

architecture test of bf_uvvm_array_of_arrays_runtime is
begin
  process
    variable v_cmd : t_cmd;
    variable p     : t_slv_array_ptr;
    variable shape : natural;
    variable last  : std_logic_vector(31 downto 0);
  begin
    for i in 0 to 7 loop
      v_cmd.data_array(i) := (others => '0');
      v_cmd.data_array(i)(7 downto 0) := x"A0";
      v_cmd.data_array(i)(3 downto 0) := (others => '1');
    end loop;
    v_cmd.data_array(2) := x"000000C3";
    v_cmd.data_array_length := 3;
    v_cmd.word_size := 8;
    -- an allocator with run-time index and element bounds
    p := new t_slv_array(0 to v_cmd.data_array_length - 1)(v_cmd.word_size - 1 downto 0);
    for i in 0 to v_cmd.data_array_length - 1 loop
      p(i) := v_cmd.data_array(i)(v_cmd.word_size - 1 downto 0);
    end loop;
    assert p'length = 3 and p(0)'length = 8 and p(0)'left = 7
      report "FAIL allocated shape" severity failure;
    assert p(1) = x"AF" and p(2) = x"C3" report "FAIL allocated values"
      severity failure;
    deallocate(p);
    -- a run-time slice passed to an unconstrained formal
    transmit(v_cmd.data_array(0 to v_cmd.data_array_length - 1), shape, last);
    assert shape = 2332 report "FAIL shape " & integer'image(shape)
      severity failure;
    assert last = x"000000C3" report "FAIL last" severity failure;
    transmit(v_cmd.data_array(4 to 5), shape, last);
    assert shape = 45232 report "FAIL static shape " & integer'image(shape)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
