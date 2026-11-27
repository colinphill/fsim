-- fsim: top=vhdl_case_choice_reflection_class_2019(sim) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 10.9, 9.4.2 a), 16.12: an enumeration literal is locally
-- static, so the VALUE_CLASS literals of STD.REFLECTION are case choices,
-- here in a subprogram of a package body. Expected values from the LRM; not
-- verified on a commercial simulator.
library std;
use std.reflection.all;

package vhdl_case_choice_reflection_class_2019_pkg is
  function class_code(c : value_class) return natural;
end package;

package body vhdl_case_choice_reflection_class_2019_pkg is
  function class_code(c : value_class) return natural is
  begin
    case c is
      when class_enumeration => return 1;
      when class_integer => return 2;
      when others => return 0;
    end case;
  end function;
end package body;

library std;
use std.reflection.all;
use work.vhdl_case_choice_reflection_class_2019_pkg.all;

entity vhdl_case_choice_reflection_class_2019 is
end entity;

architecture sim of vhdl_case_choice_reflection_class_2019 is
begin
  process is
  begin
    assert class_code(class_enumeration) = 1 severity failure;
    assert class_code(class_integer) = 2 severity failure;
    assert class_code(class_floating) = 0 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
