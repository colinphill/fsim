-- fsim: top=vhdl_floating_type_constant_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.2.3.1 and 5.2.5.1: a range constraint without units
-- defines a floating type when its bounds are of a floating type, whatever
-- the bounds are written as: here constants of type REAL declared in another
-- package. The type is a floating type (its values, attributes and
-- arithmetic are those of a floating type), as for a type whose bounds are
-- abstract literals. Values confirmed on Vivado xsim 2025.2.1.
package vhdl_floating_type_constant_bounds_pkg is
  constant lo : real := -1.5;
  constant hi : real := 2.5;
end package;

use work.vhdl_floating_type_constant_bounds_pkg.all;

entity vhdl_floating_type_constant_bounds is
end entity;

architecture sim of vhdl_floating_type_constant_bounds is
  type flt is range lo to hi;
  type lit is range -1.5 to 2.5;
  constant c : flt := 1.25;
  signal s : flt := 0.75;
begin
  process
    variable failures : natural := 0;
    variable l : lit := 1.25;
  begin
    if c * 2.0 /= 2.5 then failures := failures + 1; end if;
    if s + 0.5 /= flt'(1.25) then failures := failures + 1; end if;
    if flt'high /= 2.5 or flt'low /= -1.5 then failures := failures + 1; end if;
    if flt'image(c) /= lit'image(l) then failures := failures + 1; end if;
    if c / 2.0 /= 0.625 then failures := failures + 1; end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;
