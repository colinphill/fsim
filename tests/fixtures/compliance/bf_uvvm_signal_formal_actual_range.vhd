-- fsim: top=bf_uvvm_signal_formal_actual_range(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.2.2.3, 4.2.2.2: a signal formal of an unconstrained
-- array type denotes its actual signal, index range included; passed on as
-- the actual of a constant formal, that formal takes the signal's range.
-- UVVM sbi_bfm_pkg sbi_write passes its `signal addr : inout unsigned` to
-- bfm_common_pkg normalize_and_check(value, target : unsigned) (target'length);
-- fsim failed to lower the call (FSIM-ELAB-HIR-001, FSIM-ELAB-VHARRAYATTR-001).
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package bf_uvvm_signal_formal_actual_range_pkg is
  impure function norm(constant value  : in std_logic_vector;
                       constant target : in std_logic_vector) return std_logic_vector;
  impure function norm(constant value  : in unsigned;
                       constant target : in unsigned) return unsigned;
  procedure bfm_write(constant addr_value : in unsigned;
                      signal addr         : inout unsigned);
end package;

package body bf_uvvm_signal_formal_actual_range_pkg is
  impure function norm(constant value  : in std_logic_vector;
                       constant target : in std_logic_vector) return std_logic_vector is
    alias a_value : std_logic_vector(value'length - 1 downto 0) is value;
    variable v    : std_logic_vector(target'length - 1 downto 0) := (others => '0');
  begin
    v(a_value'length - 1 downto 0) := a_value;
    return v;
  end function;

  impure function norm(constant value  : in unsigned;
                       constant target : in unsigned) return unsigned is
  begin
    return unsigned(norm(std_logic_vector(value), std_logic_vector(target)));
  end function;

  procedure bfm_write(constant addr_value : in unsigned;
                      signal addr         : inout unsigned) is
    variable v_addr : unsigned(addr'length - 1 downto 0) := norm(addr_value, addr);
  begin
    assert addr'left = 4 and addr'right = 1
      report "FAIL range " & integer'image(addr'left) & " "
        & integer'image(addr'right)
      severity failure;
    addr <= v_addr;
    wait for 1 ns;
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_uvvm_signal_formal_actual_range_pkg.all;

entity bf_uvvm_signal_formal_actual_range is
end entity;

architecture test of bf_uvvm_signal_formal_actual_range is
  signal addr : unsigned(4 downto 1) := (others => '0');
begin
  process
    procedure local_write(constant v : in natural) is
    begin
      bfm_write(to_unsigned(v, 3), addr);
    end procedure;
  begin
    local_write(5);
    assert addr = "0101" report "FAIL addr" severity failure;
    bfm_write(to_unsigned(9, 4), addr);
    assert addr = "1001" report "FAIL addr 2" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
