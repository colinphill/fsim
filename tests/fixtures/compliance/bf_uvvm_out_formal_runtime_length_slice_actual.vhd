-- fsim: top=bf_uvvm_out_formal_runtime_length_slice_actual(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.2, 8.5, 10.6.2.1: an out or inout variable formal of
-- an unconstrained array type takes the index range of its slice actual,
-- here a slice whose bounds and length are known only when the call runs,
-- and its value is copied back into that slice, leaving the rest of the
-- variable as it was. The UVVM uart_rx_vvc shape: `uart_receive(data_value
-- => v_read_data(v_num_data_bits - 1 downto 0), ...)`, the BFM writing
-- `data_value := (data_value'range => 'X')` and then the received bits.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_out_formal_runtime_length_slice_actual is
end entity;

architecture t of bf_uvvm_out_formal_runtime_length_slice_actual is
  type t_cfg is record
    num_data_bits : natural range 5 to 8;
  end record;

  procedure receive(variable data_value : out std_logic_vector; constant config : in t_cfg;
                    variable seen_left, seen_length : out integer) is
    variable v : std_logic_vector(config.num_data_bits - 1 downto 0);
  begin
    seen_left := data_value'left;
    seen_length := data_value'length;
    data_value := (data_value'range => 'X');
    for i in 0 to config.num_data_bits - 1 loop
      v(i) := '1' when i mod 2 = 0 else '0';
    end loop;
    data_value := v;
  end procedure;

  procedure update(variable data : inout bit_vector; constant fill : in bit) is
  begin
    for i in data'range loop
      data(i) := fill xor data(i);
    end loop;
  end procedure;
begin
  process
    variable v_read_data : std_logic_vector(7 downto 0) := (others => 'U');
    variable v_num_data_bits : natural := 5;
    variable cfg : t_cfg := (num_data_bits => 5);
    variable l, n : integer;
    variable b : bit_vector(0 to 9) := "0011001100";
    variable lo, hi : natural := 2;
  begin
    receive(v_read_data(v_num_data_bits - 1 downto 0), cfg, l, n);
    assert l = 4 and n = 5 report "FAIL formal range" severity failure;
    assert v_read_data = "UUU10101" report "FAIL five bits " & to_string(v_read_data) severity failure;

    v_num_data_bits := 8;
    cfg := (num_data_bits => 8);
    receive(v_read_data(v_num_data_bits - 1 downto 0), cfg, l, n);
    assert l = 7 and n = 8 and v_read_data = "01010101" report "FAIL eight bits" severity failure;

    hi := 6;
    update(b(lo to hi), '1');
    assert b = "0000110100" report "FAIL inout slice " & to_string(b) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
