-- fsim-expect: FSIM-RUN-ASSERT-0001 top=vhdl_port_default_assertion_failure_20261127 std=2008 severity=fatal
-- fsim-expect-text: h wants 4
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.3.5, 6.5.2, 10.3: elaborating the port q of u evaluates
-- its default expression, the initial value of the driver of q, so h runs
-- and its assertion fails with severity failure. The failure reports as
-- the same assertion at run time and stops elaboration (lead decision
-- 11-27); it used to be dropped and the design elaborated. Vivado xsim
-- 2025.2.1 prints the failure as an elaboration warning and continues.
package vhdl_port_default_assertion_failure_20261127_p is
  function h(n : natural) return bit_vector;
end package;

package body vhdl_port_default_assertion_failure_20261127_p is
  function h(n : natural) return bit_vector is
    variable v : bit_vector(3 downto 0) := (others => '0');
  begin
    for i in 0 to 3 loop
      v(i) := '1';
    end loop;
    assert n = 4 report "h wants 4" severity failure;
    return v;
  end function;
end package body;

use work.vhdl_port_default_assertion_failure_20261127_p.all;
entity vhdl_port_default_assertion_failure_20261127_c is
  port (q : out bit_vector(3 downto 0) := h(3));
end entity;

architecture rtl of vhdl_port_default_assertion_failure_20261127_c is
begin
end architecture;

entity vhdl_port_default_assertion_failure_20261127 is
end entity;

architecture rtl of vhdl_port_default_assertion_failure_20261127 is
  signal s : bit_vector(3 downto 0);
begin
  u : entity work.vhdl_port_default_assertion_failure_20261127_c port map (q => s);
  process
  begin
    report "s=" & to_string(s);
    wait;
  end process;
end architecture;
