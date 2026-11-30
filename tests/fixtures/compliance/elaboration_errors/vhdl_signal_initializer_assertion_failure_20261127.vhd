-- fsim-expect: FSIM-RUN-ASSERT-0001 top=vhdl_signal_initializer_assertion_failure_20261127 std=2008 severity=fatal
-- fsim-expect-text: f wants 4
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.5, 10.3: elaborating the declaration of s
-- evaluates its initial value, so f runs and its assertion fails with
-- severity failure. The failure reports as the same assertion at run time
-- (the run-time diagnostic with the assertion's place and message) and
-- stops elaboration (lead decision 11-27); it used to be FSIM-ELAB-HIR-001
-- "not a bounded integral value". Vivado xsim 2025.2.1 prints the failure
-- as an elaboration warning and continues.
entity vhdl_signal_initializer_assertion_failure_20261127 is
end entity;

architecture rtl of vhdl_signal_initializer_assertion_failure_20261127 is
  function f(n : integer) return integer is
  begin
    assert n = 4 report "f wants 4" severity failure;
    return n;
  end function;
  signal s : integer := f(3);
begin
  process
  begin
    report "s=" & integer'image(s);
    wait;
  end process;
end architecture;
