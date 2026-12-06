-- fsim: top=bf_uvvm_signal_init_string_function(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A signal's initial value is the value of its default expression, evaluated
-- when the declaration is elaborated (IEEE 1076-2008 6.4.2.3, 14.4.2.5); here
-- a call of a function returning STRING, and of one returning a record of a
-- resolved subtype whose body copies a slice of its unconstrained STRING
-- formal into a record element (10.6.2.1). UVVM td_target_support_pkg:
-- signal CLOCK_GENERATOR_VVCT : t_vvc_target_record :=
-- set_vvc_target_defaults(C_VVC_NAME).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
package bf_uvvm_signal_init_string_function_p is
  type t_target_unresolved is record
    trigger : std_logic;
    name    : string(1 to 8);
    index   : integer;
  end record;
  constant C_TARGET_DEFAULT : t_target_unresolved :=
    (trigger => 'L', name => (others => '?'), index => -1);
  type t_target_drivers is array (natural range <>) of t_target_unresolved;
  function resolved(drivers : t_target_drivers) return t_target_unresolved;
  subtype t_target is resolved t_target_unresolved;
  function target_defaults(name : string) return t_target;
  function padded(name : string) return string;
end package;

package body bf_uvvm_signal_init_string_function_p is
  function resolved(drivers : t_target_drivers) return t_target_unresolved is
  begin
    return drivers(drivers'low);
  end function;

  function target_defaults(name : string) return t_target is
    variable v_rec : t_target := C_TARGET_DEFAULT;
  begin
    v_rec.name                   := (others => NUL);
    v_rec.name(1 to name'length) := name;
    return v_rec;
  end function;

  function padded(name : string) return string is
    variable r : string(1 to 8) := (others => '.');
  begin
    r(1 to name'length) := name;
    return r;
  end function;
end package body;

use work.bf_uvvm_signal_init_string_function_p.all;
package bf_uvvm_signal_init_string_function_vvc is
  constant C_VVC_NAME : string := "CLK_VVC";
  signal VVCT  : t_target := target_defaults(C_VVC_NAME);
  signal TAG_TEXT : string(1 to 8) := padded("ab");
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_signal_init_string_function_p.all;
use work.bf_uvvm_signal_init_string_function_vvc.all;
entity bf_uvvm_signal_init_string_function is
end entity;

architecture t of bf_uvvm_signal_init_string_function is
  signal local_text : string(1 to 8) := padded("xyz");
begin
  process
  begin
    assert VVCT.name(1 to 7) = C_VVC_NAME and VVCT.name(8) = NUL
      and VVCT.index = -1 and VVCT.trigger = 'L'
      report "FAIL: record initializer" severity failure;
    assert TAG_TEXT = "ab......" report "FAIL: package STRING initializer" severity failure;
    assert local_text = "xyz....." report "FAIL: architecture STRING initializer" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
