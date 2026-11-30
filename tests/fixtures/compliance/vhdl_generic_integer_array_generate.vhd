-- fsim: top=vhdl_generic_integer_array_generate(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.6.2, 11.8 and 14.4.2.1: the value of a generic constant
-- of an integer array type is the value of its actual; an element of it is
-- globally static, so it can select an if-generate branch of the instance.
-- Values confirmed on Vivado xsim 2025.2.1.
package vhdl_generic_integer_array_generate_pkg is
  type int_array is array (integer range <>) of integer;
end package;

use work.vhdl_generic_integer_array_generate_pkg.all;

entity vhdl_generic_integer_array_generate_cell is
  generic (i : int_array(1 to 3) := (10, 10, 10));
end entity;

architecture sim of vhdl_generic_integer_array_generate_cell is
begin
  good : if i(1) = -5 and i(2) = 6 and i(3) = 7 generate
    process
    begin
      report "PASS";
      wait;
    end process;
  end generate;
  bad : if i(1) /= -5 or i(2) /= 6 or i(3) /= 7 generate
    process
    begin
      report "FAIL generate branch" severity error;
      wait;
    end process;
  end generate;
end architecture;

use work.vhdl_generic_integer_array_generate_pkg.all;

entity vhdl_generic_integer_array_generate is
end entity;

architecture sim of vhdl_generic_integer_array_generate is
begin
  u : entity work.vhdl_generic_integer_array_generate_cell
    generic map (i => (-5, 6, 7));
end architecture;
