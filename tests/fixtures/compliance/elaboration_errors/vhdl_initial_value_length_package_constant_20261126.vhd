-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_initial_value_length_package_constant_20261126 std=2008
-- fsim-expect-text: does not have the length of the object's subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.5, 10.6.2.1: the value of a package constant of the
-- array subtype BIT_VECTOR(3 downto 0) has its length; the 3-element string
-- literal is an error at elaboration, never folded and extended to 4 bits.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
package vhdl_initial_value_length_package_constant_20261126_pkg is
  constant pc : bit_vector(3 downto 0) := "101";
end package;

use work.vhdl_initial_value_length_package_constant_20261126_pkg.all;

entity vhdl_initial_value_length_package_constant_20261126 is
end entity;

architecture sim of vhdl_initial_value_length_package_constant_20261126 is
begin
  p : process is
  begin
    report "pc=" & to_string(pc);
    wait;
  end process;
end architecture;
