-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_initial_value_length_function_constant_20261126 std=2008
-- fsim-expect-text: does not have the length of the object's subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.5, 6.4.2.2: the value of a constant's initial value
-- expression belongs to the constant's subtype after the implicit subtype
-- conversion, which never extends or truncates an array. Function three
-- returns a 3-element BIT_VECTOR; the package constant has the subtype
-- BIT_VECTOR(3 downto 0), so its elaboration is an error, whatever form the
-- expression has (here a function call, not a literal).
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666).
package vhdl_initial_value_length_function_constant_pkg is
  function three return bit_vector;
end package;

package body vhdl_initial_value_length_function_constant_pkg is
  function three return bit_vector is
  begin
    return "101";
  end function;
end package body;

use work.vhdl_initial_value_length_function_constant_pkg.all;
package vhdl_initial_value_length_function_constant_use is
  constant pc : bit_vector(3 downto 0) := three;
end package;

use work.vhdl_initial_value_length_function_constant_use.all;
entity vhdl_initial_value_length_function_constant_20261126 is
end entity;

architecture sim of vhdl_initial_value_length_function_constant_20261126 is
begin
  p : process is
  begin
    report "pc=" & to_string(pc);
    wait;
  end process;
end architecture;
