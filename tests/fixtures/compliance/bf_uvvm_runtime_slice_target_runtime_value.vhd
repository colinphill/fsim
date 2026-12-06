-- fsim: top=bf_uvvm_runtime_slice_target_runtime_value(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice of a run-time-bounded variable, with run-time bounds, is assigned a
-- value whose length is known only at run time (IEEE 1076-2008 10.6.2.1,
-- 8.5): the lengths are checked, then the elements are assigned by
-- position. UVVM bfm_common_pkg normalize_and_check:
-- v_normalized_value(a_value'length - 1 downto 0) := a_value, with value and
-- target both of run-time length. The design has an access type of an
-- unconstrained array, so run-time-bounded objects are held as shaped
-- objects.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee; use ieee.std_logic_1164.all;
package bf_uvvm_runtime_slice_target_runtime_value_pkg is
  type t_iv_ptr is access integer_vector;
  function norm(constant value : std_logic_vector; constant target : std_logic_vector) return std_logic_vector;
end package;
package body bf_uvvm_runtime_slice_target_runtime_value_pkg is
  function norm(constant value : std_logic_vector; constant target : std_logic_vector) return std_logic_vector is
    alias a_value  : std_logic_vector(value'length - 1 downto 0) is value;
    alias a_target : std_logic_vector(target'length - 1 downto 0) is target;
    variable r : std_logic_vector(target'length - 1 downto 0);
  begin
    if a_value'length > a_target'length then
      r := a_value(a_target'length - 1 downto 0);
    elsif a_value'length = a_target'length then
      r := a_value;
    else
      r := (others => '0');
      r(a_value'length - 1 downto 0) := a_value;
    end if;
    return r;
  end function;
end package body;
library ieee; use ieee.std_logic_1164.all; use work.bf_uvvm_runtime_slice_target_runtime_value_pkg.all;
entity bf_uvvm_runtime_slice_target_runtime_value is end entity;
architecture t of bf_uvvm_runtime_slice_target_runtime_value is
  signal vv : natural := 8;
  impure function mk(n : natural) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '0');
  begin
    r(0) := '1';
    return r;
  end function;
begin
  process
    variable d : std_logic_vector(7 downto 0);
  begin
    wait for 1 ns;
    d := norm(mk(vv - 4), mk(vv));
    assert d = x"01" report "FAIL narrow dyn" severity failure;
    d := norm(mk(vv + 4), mk(vv));
    assert d = x"01" report "FAIL wide dyn" severity failure;
    report "PASS"; wait;
  end process;
end architecture;
