-- fsim-expect: FSIM-HDL-REPORT top=vhdl_signal_initializer_assertion_error_20261127 std=2008
-- fsim-expect-text: g sees an odd count
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.5, 10.3: elaborating the declaration of v runs g,
-- whose loop leaves an odd count, and its assertion fails with severity
-- error. It reports as the same assertion at run time (the HDL report line
-- with severity error) and stops elaboration (lead decision 11-27); the
-- report used to be dropped and the design elaborated. Vivado xsim
-- 2025.2.1 prints nothing for it and continues.
entity vhdl_signal_initializer_assertion_error_20261127 is
end entity;

architecture rtl of vhdl_signal_initializer_assertion_error_20261127 is
  function g(n : natural) return bit_vector is
    variable v : bit_vector(3 downto 0) := (others => '0');
    variable k : natural := 0;
  begin
    for i in 1 to n loop
      k := k + 1;
      v(i mod 4) := '1';
    end loop;
    assert k mod 2 = 0 report "g sees an odd count" severity error;
    return v;
  end function;
  signal v : bit_vector(3 downto 0) := g(3);
begin
  process
  begin
    report "v=" & to_string(v);
    wait;
  end process;
end architecture;
