-- fsim-expect: FSIM-VHDL-NAME-009 std=2008 lines=24-39
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=42-60
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=63-78
-- fsim-expect: FSIM-VHDL-ASSOC-002 std=2008 lines=81-96
-- fsim-expect: FSIM-VHDL-ASSOC-002 std=2008 lines=99-114
-- fsim-expect: FSIM-VHDL-ASSOC-002 std=2008 lines=117-141
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=144-168
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=171-197
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=200-224
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=227-250
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=253-276
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=279-295
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=298-313
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=316-325
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=328-343
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 lines=346-360
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=363-387
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=390-399
-- fsim-expect: FSIM-VHDL-ATTR-002 std=2008 lines=402-423
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 19 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== t63_record_lone_extended_element_basic_suffix ====
-- IEEE 1076-2019 8.3, 15.4.3: the suffix f is a basic identifier and the
-- record's only element \f\ an extended one; they are distinct, so r.f
-- names no element of the record type. Vivado xsim 2025.2.1 rejects it too.
-- Expected: FSIM-VHDL-NAME-009.
-- fsim-standard: 2008
entity t63 is
end entity;
architecture rtl of t63 is
  type rec is record
    \f\ : integer;
  end record;
  signal r : rec;
  signal s : integer;
begin
  s <= r.f;
end architecture;

-- ==== t66_entity_name_hides_constant_in_architecture ====
-- IEEE 1076-2008 12.2, 12.4 a): within a design unit the unit's simple name is
-- a homograph whose immediate scope encloses the place (an architecture
-- body's scope is the body; a primary unit's encloses its secondary units),
-- so a potentially visible declaration of the same designator is not made
-- directly visible. nvc 1.23.1 and Vivado xsim 2025.2.1 reject this unit.
-- Expected: FSIM-VHDL-TYPE-001 (bar names the entity, not the constant).
-- fsim-standard: 2008
package t66_p is
  attribute foo : boolean;
  constant bar : integer := 5;
  constant k : integer := 1;
end package;
use work.t66_p.all;
entity bar is end entity;
use work.t66_p.all;
architecture a of bar is
  constant c : integer := bar;
begin
end architecture;

-- ==== t67_package_name_hides_constant ====
-- IEEE 1076-2008 12.2, 12.4 a): within a design unit the unit's simple name is
-- a homograph whose immediate scope encloses the place (an architecture
-- body's scope is the body; a primary unit's encloses its secondary units),
-- so a potentially visible declaration of the same designator is not made
-- directly visible. nvc 1.23.1 and Vivado xsim 2025.2.1 reject this unit.
-- Expected: FSIM-VHDL-TYPE-001 (k names the package, not the constant).
-- fsim-standard: 2008
package t67_p is
  attribute foo : boolean;
  constant bar : integer := 5;
  constant k : integer := 1;
end package;
use work.t67_p.all;
package k is
  constant c : integer := k;
end package;

-- ==== vhdl_function_signal_formal_constant_actual_rejected_batch59 ====
entity vhdl_function_signal_formal_constant_actual_rejected_batch59 is
end entity;

architecture sim of vhdl_function_signal_formal_constant_actual_rejected_batch59 is
  function event_now(signal value : in bit_vector) return boolean is
  begin
    return value'event;
  end function;
  constant fixed_value : bit_vector(0 to 2) := "000";
begin
  check : process
  begin
    assert not event_now(fixed_value) severity failure;
    wait;
  end process;
end architecture;

-- ==== vhdl_function_signal_formal_variable_actual_rejected_batch59 ====
entity vhdl_function_signal_formal_variable_actual_rejected_batch59 is
end entity;

architecture sim of vhdl_function_signal_formal_variable_actual_rejected_batch59 is
  function event_now(signal value : in bit_vector) return boolean is
  begin
    return value'event;
  end function;
begin
  check : process
    variable local_value : bit_vector(0 to 2) := "000";
  begin
    assert not event_now(local_value) severity failure;
    wait;
  end process;
end architecture;

-- ==== vhdl_function_signal_formal_variable_record_element_rejected_bd2 ====
-- A record element of a variable is not a signal name (IEEE 1076-2019 8.3,
-- 4.2.2.2), so it is no actual for a user function's signal formal.
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_function_signal_formal_variable_record_element_rejected_bd2 is
end entity;

architecture sim of vhdl_function_signal_formal_variable_record_element_rejected_bd2 is
  type pins is record
    clk : std_logic;
    d : std_logic;
  end record;
  function event_now(signal s : in std_logic) return boolean is
  begin
    return s'event;
  end function;
begin
  check : process
    variable local_pins : pins := ('0', '0');
  begin
    assert not event_now(local_pins.clk) severity failure;
    wait;
  end process;
end architecture;

-- ==== vhdl_name_no_value_function_assignment ====
-- IEEE 1076-2008 9.3.4, 6.5.7.1, 10.6.2.1, 12.5: F has the formal X without
-- a default; its name written without actuals is no function call, so it
-- is no expression of the target's type.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3340).

entity vhdl_name_no_value_function_assignment is
end entity;

architecture test of vhdl_name_no_value_function_assignment is
  function f(x : integer) return integer is
  begin
    return x;
  end function;
  procedure p is
  begin
  end procedure;
begin
  process
    variable b : boolean;
    variable i : integer;
  begin
    i := f;
    wait;
  end process;
end architecture;

-- ==== vhdl_name_no_value_function_condition ====
-- IEEE 1076-2008 9.3.4, 6.5.7.1, 10.2, 12.5: F has the formal X without a
-- default; its name written without actuals is no function call, so it is
-- no condition.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3340).

entity vhdl_name_no_value_function_condition is
end entity;

architecture test of vhdl_name_no_value_function_condition is
  function f(x : integer) return integer is
  begin
    return x;
  end function;
  procedure p is
  begin
  end procedure;
begin
  process
    variable b : boolean;
    variable i : integer;
  begin
    if f then
      null;
    end if;
    wait;
  end process;
end architecture;

-- ==== vhdl_name_no_value_function_relation ====
-- IEEE 1076-2008 9.3.4, 6.5.7.1, 12.5: F has the formal X without a default;
-- its name written without actuals is no function call, so the relation
-- has no interpretation.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-724).

entity vhdl_name_no_value_function_relation is
end entity;

architecture test of vhdl_name_no_value_function_relation is
  function f(x : integer) return integer is
  begin
    return x;
  end function;
  procedure p is
  begin
  end procedure;
begin
  process
    variable b : boolean;
    variable i : integer;
  begin
    b := f = 0;
    wait;
  end process;
end architecture;

-- ==== vhdl_name_no_value_procedure_assignment ====
-- IEEE 1076-2008 4.2.1, 9.1, 10.6.2.1, 12.5: P is a procedure; its name
-- denotes no value, so it is no expression of the target's type.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-1471).

entity vhdl_name_no_value_procedure_assignment is
end entity;

architecture test of vhdl_name_no_value_procedure_assignment is
  function f(x : integer) return integer is
  begin
    return x;
  end function;
  procedure p is
  begin
  end procedure;
begin
  process
    variable b : boolean;
    variable i : integer;
  begin
    i := p;
    wait;
  end process;
end architecture;

-- ==== vhdl_name_no_value_procedure_relation ====
-- IEEE 1076-2008 4.2.1, 9.1, 12.5: P is a procedure; its name denotes no
-- value, so the relation has no interpretation.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-724).

entity vhdl_name_no_value_procedure_relation is
end entity;

architecture test of vhdl_name_no_value_procedure_relation is
  function f(x : integer) return integer is
  begin
    return x;
  end function;
  procedure p is
  begin
  end procedure;
begin
  process
    variable b : boolean;
    variable i : integer;
  begin
    b := p = 0;
    wait;
  end process;
end architecture;

-- ==== vhdl_name_no_value_std_env_procedure ====
-- IEEE 1076-2008 16.5, 4.2.1, 9.1, 12.5: STOP of STD.ENV is a procedure; its
-- name denotes no value, so the relation has no interpretation.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-724).
use std.env.all;

entity vhdl_name_no_value_std_env_procedure is
end entity;

architecture test of vhdl_name_no_value_std_env_procedure is
begin
  process
    variable b : boolean;
  begin
    b := stop = 0;
    wait;
  end process;
end architecture;

-- ==== vhdl_own_unit_name_function ====
-- IEEE 1076-2019 12.3, 12.4 a): in entity NOW the name NOW denotes the
-- entity; STD.STANDARD's function NOW is a homograph of it (overloading is
-- allowed for at most one of the two) and is not made directly visible, so
-- no interpretation of NOW is a TIME value. nvc 1.23.1 and Vivado xsim
-- 2025.2.1 refuse it.
entity now is
end entity;

architecture a of now is
begin
  process
  begin
    report time'image(now);
    wait;
  end process;
end architecture;

-- ==== vhdl_own_unit_name_unit_value ====
-- IEEE 1076-2019 12.3, 12.4 a): in entity NS the name NS denotes the entity,
-- which hides STD.STANDARD's unit NS of TIME, so NS is no TIME value. nvc
-- 1.23.1 and Vivado xsim 2025.2.1 refuse it.
entity ns is
end entity;

architecture a of ns is
  constant c : time := ns;
begin
end architecture;

-- ==== vhdl_physical_unit_hidden_by_signal ====
-- IEEE 1076-2019 5.2.4.1, 12.3: the signal NS declared in the architecture
-- hides STD.STANDARD's unit NS of TIME within it, so the unit name of
-- `1 ns` denotes the signal, no unit. nvc 1.23.1 and Vivado xsim 2025.2.1
-- refuse it.
entity vhdl_physical_unit_hidden_by_signal is
end entity;

architecture a of vhdl_physical_unit_hidden_by_signal is
  signal ns : bit;
begin
  process
  begin
    wait for 1 ns;
    wait;
  end process;
end architecture;

-- ==== vhdl_physical_unit_own_name_delay ====
-- IEEE 1076-2019 5.2.4.1, 12.3, 12.4 a): the unit name of a physical literal
-- is a name resolved by visibility. In entity NS the name NS denotes the
-- entity, which hides STD.STANDARD's unit NS of TIME, so `1 ns` has no unit.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 refuse it.
entity ns_c12 is
end entity;

architecture a of ns_c12 is
begin
  process
  begin
    wait for 1 ns_c12;
    wait;
  end process;
end architecture;

-- ==== vhdl_record_conversion_2008_20261126 ====
-- IEEE 1076-2008 9.3.6: only abstract numeric types and array types are
-- closely related to other types; two record types are not (record types
-- become closely related in IEEE 1076-2019 9.3.6). Vivado xsim 2025.2.1
-- rejects the conversion (VRFC 10-3167).
entity vhdl_record_conversion_2008_20261126 is
end entity;

architecture a of vhdl_record_conversion_2008_20261126 is
    type r1 is record
        a : integer;
        b : bit;
    end record;
    type r2 is record
        a : integer;
        b : bit;
    end record;
begin
    process
        variable x : r1 := (a => 1, b => '1');
        variable y : r2;
    begin
        y := r2(x);
        wait;
    end process;
end architecture;

-- ==== vhdl_subtype_bound_wrong_type ====
-- IEEE 1076-2008 5.2.1, 5.3.2.2 (via 6.3): the bounds of the range
-- constraint of a subtype indication are of the type its type mark denotes;
-- 1.5 is no INTEGER value.
entity vhdl_subtype_bound_wrong_type is
end entity;

architecture a of vhdl_subtype_bound_wrong_type is
  subtype z is integer range 10 downto 1.5;
begin
end architecture;

-- ==== vhdl_user_attribute_hidden_entity_undecorated ====
-- IEEE 1076-2019 7.2, 8.6, 12.3: within the block, `s` denotes the
-- block-local signal, which hides the architecture's `s`. No attribute
-- specification decorates the block-local signal with `r`, so `s'r` is an
-- error (7.2 NOTE 1); the architecture signal's value does not apply.
entity vhdl_user_attribute_hidden_entity_undecorated is
end entity;

architecture a of vhdl_user_attribute_hidden_entity_undecorated is
  attribute r : integer;
  signal s : bit;
  attribute r of s : signal is 1;
begin
  inner : block
    signal s : bit;
  begin
    check : process
    begin
      assert s'r = 1 severity failure;
      wait;
    end process;
  end block;
end architecture;
