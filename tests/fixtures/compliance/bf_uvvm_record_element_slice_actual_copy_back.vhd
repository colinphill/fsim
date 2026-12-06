-- fsim: top=bf_uvvm_record_element_slice_actual_copy_back(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.2, 6.5.7.1, 8.3, 8.5: the actual of an inout or out
-- variable formal is a slice or an element of a record element of a
-- variable (the UVVM uart_tx_vvc shape `random(seed1, seed2,
-- v_cmd.data(v_num_data_bits - 1 downto 0))`). The slice has static bounds
-- or bounds known only when the call runs; on return the formal's value is
-- copied into those elements of the record element, and no other element
-- of the record changes.
-- nvc 1.23.1 PASS; Vivado xsim 2025.2.1 PASS.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_record_element_slice_actual_copy_back is
end entity;

architecture t of bf_uvvm_record_element_slice_actual_copy_back is
  type t_inner is record
    bits : std_logic_vector(7 downto 0);
    tag : natural;
  end record;
  type t_cmd is record
    data : std_logic_vector(15 downto 0);
    num_words : natural;
    inner : t_inner;
  end record;
  type t_cmds is array (0 to 2) of t_cmd;

  procedure fill(variable v_target : inout std_logic_vector) is
    variable v_length : integer := v_target'length;
  begin
    for i in 0 to v_length - 1 loop
      v_target(v_target'right + i) := '1' when i mod 2 = 0 else '0';
    end loop;
  end procedure;

  procedure set_one(variable b : out std_logic) is
  begin
    b := '1';
  end procedure;
begin
  process
    variable v_cmd : t_cmd := ((others => 'Z'), 7, ((others => 'Z'), 9));
    variable v_cmds : t_cmds := (others => ((others => 'Z'), 3, ((others => 'Z'), 4)));
    variable n : natural := 5;
  begin
    fill(v_cmd.data(4 downto 0));
    assert v_cmd.data = "ZZZZZZZZZZZ10101" report "FAIL static slice: " & to_string(v_cmd.data) severity failure;
    for idx in 1 to 2 loop
      fill(v_cmd.data(n + 7 downto 8));
      n := n + 1;
    end loop;
    assert v_cmd.data = "ZZ010101ZZZ10101" report "FAIL run-time slice: " & to_string(v_cmd.data) severity failure;
    set_one(v_cmd.data(15));
    fill(v_cmd.inner.bits(n - 4 downto 1));
    assert v_cmd.data = "1Z010101ZZZ10101" and v_cmd.num_words = 7
      report "FAIL element: " & to_string(v_cmd.data) severity failure;
    assert v_cmd.inner.bits = "ZZZZ101Z" and v_cmd.inner.tag = 9
      report "FAIL nested: " & to_string(v_cmd.inner.bits) severity failure;
    fill(v_cmds(1).data(n - 1 downto 0));
    assert v_cmds(1).data = "ZZZZZZZZZ1010101" and v_cmds(1).num_words = 3
      and v_cmds(0).data = (15 downto 0 => 'Z') and v_cmds(2).data = (15 downto 0 => 'Z')
      report "FAIL array element: " & to_string(v_cmds(1).data) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
