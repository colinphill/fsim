-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_initial_value_length_evaluated_constant_20261126 std=2008
-- fsim-expect-text: does not have the length of the object's subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.5, 14.4.2.1: the initial value of an architecture
-- constant is evaluated when its declaration is elaborated. ones(3), whose
-- loop builds a 3-element BIT_VECTOR, has no static value here; its value
-- does not have the length of BIT_VECTOR(3 downto 0), so the elaboration is
-- an error rather than a constant read back with another length.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666).
package vhdl_initial_value_length_evaluated_constant_pkg is
  function ones(n : natural) return bit_vector;
end package;

package body vhdl_initial_value_length_evaluated_constant_pkg is
  function ones(n : natural) return bit_vector is
    variable v : bit_vector(n - 1 downto 0);
  begin
    for i in v'range loop
      v(i) := '1';
    end loop;
    return v;
  end function;
end package body;

use work.vhdl_initial_value_length_evaluated_constant_pkg.all;
entity vhdl_initial_value_length_evaluated_constant_20261126 is
end entity;

architecture sim of vhdl_initial_value_length_evaluated_constant_20261126 is
  constant c : bit_vector(3 downto 0) := ones(3);
begin
  p : process is
  begin
    report "c=" & to_string(c) & " length " & integer'image(c'length);
    wait;
  end process;
end architecture;
