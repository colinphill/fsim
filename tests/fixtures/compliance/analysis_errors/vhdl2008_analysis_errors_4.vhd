-- fsim-expect: FSIM-ELAB-VHARRAY-010 std=2008 lines=25-50
-- fsim-expect: FSIM-ELAB-VHDLCASE-005 std=2008 lines=53-87
-- fsim-expect: FSIM-ELAB-VHASSIGN-003 std=2008 lines=90-113
-- fsim-expect: FSIM-ELAB-VHFILE-016 std=2008 lines=116-130
-- fsim-expect: FSIM-ELAB-VHDLCASE-001 std=2008 lines=133-169
-- fsim-expect: FSIM-ELAB-VHSUBTYPE-002 std=2008 lines=172-179
-- fsim-expect: FSIM-ELAB-VHPHYSICAL-004 std=2008 lines=182-193
-- fsim-expect: FSIM-ELAB-VHENUMRANGE-003 std=2008 lines=196-203
-- fsim-expect: FSIM-ELAB-VHSUBTYPE-002 std=2008 lines=206-211
-- fsim-expect: FSIM-ELAB-VHDLCASE-001 std=2008 lines=214-238
-- fsim-expect: FSIM-ELAB-VHDLCASE-001 std=2008 lines=241-256
-- fsim-expect: FSIM-ELAB-VHDLCASE-001 std=2008 lines=259-282
-- fsim-expect: FSIM-ELAB-GEN-016 std=2008 lines=285-298
-- fsim-expect: FSIM-ELAB-VHASSIGN-003 std=2008 once lines=301-315
-- fsim-expect: FSIM-ELAB-VHASSIGN-003 std=2008 once lines=318-332
-- fsim-expect: FSIM-ELAB-VHASSIGN-003 std=2008 once lines=335-353
-- fsim-expect: FSIM-ELAB-GEN-016 std=2008 lines=356-371
-- fsim-expect: FSIM-ELAB-VHINIT-002 std=2008 only lines=374-391
-- fsim-expect: FSIM-ELAB-VHARRAY-006 std=2008 only lines=394-414
-- fsim-expect: FSIM-ELAB-VHARRAY-006 std=2008 only lines=417-435
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== e5_package_body_variable_unconstrained ====
-- IEEE 1076-2008 6.4.2.4: a variable is of a constrained array subtype; a
-- subprogram of a package body is checked when the body is analyzed.
-- Vivado xsim 2025.2.1 rejects it too (xelab VRFC 10-1547).
package e5_package_body_variable_unconstrained is
  procedure run;
end package;

package body e5_package_body_variable_unconstrained is
  procedure run is
    variable v : bit_vector;
  begin
    null;
  end procedure;
end package body;

entity e5_package_body_variable_unconstrained_tb is
end entity;

architecture a of e5_package_body_variable_unconstrained_tb is
begin
  process
  begin
    work.e5_package_body_variable_unconstrained.run;
    wait;
  end process;
end architecture;

-- ==== e5_protected_body_case_coverage ====
-- IEEE 1076-2008 10.9: the choices of a case statement cover every value of
-- the expression's subtype; in a protected type body method of a package body
-- the missing others choice is reported at analysis.
-- Vivado xsim 2025.2.1 rejects it too (xelab VRFC 10-8554).
package e5_protected_body_case_coverage is
  type pt is protected
    procedure run;
  end protected;
end package;

package body e5_protected_body_case_coverage is
  type pt is protected body

    procedure run is
      variable v : integer := 1;
    begin
      case v is
        when 1 => null;
      end case;
    end procedure;
  end protected body;
end package body;

entity e5_protected_body_case_coverage_tb is
end entity;

architecture a of e5_protected_body_case_coverage_tb is
begin
  process
    variable o : work.e5_protected_body_case_coverage.pt;
  begin
    o.run;
    wait;
  end process;
end architecture;

-- ==== e5_record_constant_element_assignment ====
-- IEEE 1076-2008 10.6.2.1: the target of a variable assignment denotes a
-- variable; an element of a record constant, declared here and in a
-- package (an expanded name prefix), does not.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-2977).
package e5_record_constant_element_assignment_types is
  type rec is record
    f : integer;
  end record;
  constant c : rec := (f => 1);
end package;

entity e5_record_constant_element_assignment is
end entity;

architecture a of e5_record_constant_element_assignment is
  constant r : work.e5_record_constant_element_assignment_types.rec := (f => 1);
begin
  process
  begin
    r.f := 2;
    work.e5_record_constant_element_assignment_types.c.f := 2;
    wait;
  end process;
end architecture;

-- ==== e5_text_alias_constant_formal ====
-- IEEE 1076-2008 6.5.2, 6.6.3: a formal of a file type is of class file; a
-- constant formal whose type mark is an alias of STD.TEXTIO.TEXT is an
-- error. TEXT is known by the declaration analysis stored for the mark.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3337).
entity e5_text_alias_constant_formal is
end entity;

architecture a of e5_text_alias_constant_formal is
  alias tx is std.textio.text;
  function f(c : tx) return integer is
  begin
    return 1;
  end function;
begin
end architecture;

-- ==== e7_user_operator_not_locally_static ====
-- IEEE 1076-2019 9.4.2, 10.9: a case choice is a locally static expression.
-- "+" declared for COUNT beside its type hides the implicit one (12.3), so
-- C + 1 is a call of an explicitly declared function, which is not locally
-- static (9.4.2 lists only implicitly defined operations and the operations
-- of the standard packages): the choice is illegal although C + 1 with the
-- predefined "+" would be. Run on Vivado xsim 2025.2.1, which accepts the
-- choice (not conforming to 9.4.2); the expected code is from the LRM.
package e7_ns_ops is
    type count is range 0 to 100;
    function "+" (l, r : count) return count;
end package;

package body e7_ns_ops is
    function "+" (l, r : count) return count is
    begin
        return count(integer(l) + integer(r));
    end function;
end package body;

use work.e7_ns_ops.all;

entity e7_user_operator_not_locally_static is
end entity;

architecture test of e7_user_operator_not_locally_static is
    constant c : count := 1;
begin
    process
        variable v : count := 2;
    begin
        case v is
            when c + 1 => null;
            when others => null;
        end case;
        wait;
    end process;
end architecture;

-- ==== k5_package_body_subtype_outside ====
-- IEEE 1076-2019 5.2.1, 4.8: a subtype declared in a package body is
-- checked when the body is analyzed.
package k5_package_body_types is
  subtype base_t is integer range 0 to 3;
end package;
package body k5_package_body_types is
  subtype bad_t is base_t range -1 to 3;
end package body;

-- ==== k5_package_physical_scale_overflow ====
-- IEEE 1076-2019 5.2.4.1: an implementation limit. The position number of
-- the secondary unit OVERFLOW (its value in primary units) exceeds the
-- range of position numbers fsim supports for a physical type; the
-- package is rejected when it is analyzed.
package k5_package_physical_types is
  type distance is range 0 to 2147483647 units
    tick;
    huge = 2147483647 tick;
    giant = 2147483647 huge;
    overflow = 4 giant;
  end units distance;
end package;

-- ==== k5_package_subtype_enumeration_outside ====
-- IEEE 1076-2019 5.2.1, 5.3.2: a range constraint compatible with the
-- subtype it constrains; IDLE is outside ACTIVE_T. Decided when the
-- package is analyzed, whether or not an object uses the subtype.
package k5_package_enum_types is
  type state_t is (idle, load, running, done);
  subtype active_t is state_t range load to done;
  subtype outside_t is active_t range idle to running;
end package;

-- ==== k5_package_subtype_integer_outside ====
-- IEEE 1076-2019 5.2.1: 0 to 4 is not compatible with BASE_T (0 to 3);
-- decided when the package is analyzed.
package k5_package_integer_types is
  subtype base_t is integer range 0 to 3;
  subtype bad_t is base_t range 0 to 4;
end package;

-- ==== vhdl_case_choice_function_element ====
-- IEEE 1076-2008 10.9, 9.4.2 p): a selected name is locally static only when
-- its prefix is; F.X selects an element of the value of a call of the user
-- function F, which is not locally static.
entity vhdl_case_choice_function_element is
end entity;

architecture a of vhdl_case_choice_function_element is
  type rec is record
    x : integer;
  end record;
  function f return rec is
  begin
    return (x => 3);
  end function;
  signal s : integer := 3;
begin
  process
  begin
    case s is
      when f.x => null;
      when others => null;
    end case;
    wait;
  end process;
end architecture;

-- ==== vhdl_case_choice_package_body ====
-- IEEE 1076-2008 10.9, 9.4.2: a case choice is locally static, in a
-- subprogram of a package body as anywhere; KU + 2, KU a formal parameter,
-- is not.
package vhdl_case_choice_package_body is
  function f(ku : integer; x : integer) return integer;
end package;

package body vhdl_case_choice_package_body is
  function f(ku : integer; x : integer) return integer is
  begin
    case x is
      when ku + 2 => return 1;
      when others => return 2;
    end case;
  end function;
end package body;

-- ==== vhdl_case_choice_user_function ====
-- IEEE 1076-2008 10.9, 9.4.2 e): a case choice is locally static; a call of
-- the user function F is not, even as an actual of NUMERIC_STD.TO_SIGNED.
library ieee;
use ieee.numeric_std.all;
entity vhdl_case_choice_user_function is
end entity;

architecture a of vhdl_case_choice_user_function is
  function f(x : integer) return integer is
  begin
    return x;
  end function;
  constant amount : integer := 1;
  signal sel : signed(7 downto 0);
begin
  process
  begin
    case sel is
      when to_signed(f(amount), 8) => null;
      when others => null;
    end case;
    wait;
  end process;
end architecture;

-- ==== vhdl_case_generate_choice_signal ====
-- IEEE 1076-2008 11.8, 9.4.3: the choices of a case generate statement are
-- globally static; a signal is no globally static primary.
entity vhdl_case_generate_choice_signal is
end entity;

architecture a of vhdl_case_generate_choice_signal is
  signal s : integer := 1;
  constant c : integer := 1;
begin
  g : case c generate
    when s => begin end;
    when others => begin end;
  end generate;
end architecture;

-- ==== vhdl_constant_target_boolean_20261126 ====
-- IEEE 1076-2008 10.6.2.1, 6.4.2.2: the target of a variable assignment
-- names a variable; a BOOLEAN constant is not one. Vivado xsim 2025.2.1
-- rejects it (VRFC 10-2977).
entity vhdl_constant_target_boolean_20261126 is
end entity;

architecture a of vhdl_constant_target_boolean_20261126 is
begin
    process
        constant done : boolean := true;
    begin
        done := false;
        wait;
    end process;
end architecture;

-- ==== vhdl_constant_target_integer_20261126 ====
-- IEEE 1076-2008 10.6.2.1, 6.4.2.2: the target of a variable assignment
-- names a variable; an INTEGER constant whose value is static (3 + 1) is
-- not one. Vivado xsim 2025.2.1 rejects it (VRFC 10-2977).
entity vhdl_constant_target_integer_20261126 is
end entity;

architecture a of vhdl_constant_target_integer_20261126 is
    constant k : integer := 3 + 1;
begin
    process
    begin
        k := 4;
        wait;
    end process;
end architecture;

-- ==== vhdl_constant_target_natural_20261126 ====
-- IEEE 1076-2008 10.6.2.1, 6.4.2.2: the target of a variable assignment
-- names a variable; a NATURAL constant whose value a function call gives
-- is not one. Vivado xsim 2025.2.1 rejects it (VRFC 10-2977).
entity vhdl_constant_target_natural_20261126 is
end entity;

architecture a of vhdl_constant_target_natural_20261126 is
    function f(x : integer) return integer is
    begin
        return x;
    end function;
begin
    process
        constant k : natural := f(2);
    begin
        k := k + 1;
        wait;
    end process;
end architecture;

-- ==== vhdl_generate_condition_impure_function ====
-- IEEE 1076-2008 11.8, 9.4.3 i): the condition of an if generate statement
-- is globally static; a call of an impure function is not.
entity vhdl_generate_condition_impure_function is
end entity;

architecture sim of vhdl_generate_condition_impure_function is
  impure function get_true return boolean is
  begin
    return true;
  end function;
begin
  g : if get_true generate
  end generate;
end architecture;
-- Vivado xsim 2025.2.1 (11-25): accepted with no diagnostic; lax against IEEE 1076-2008 11.8 and
-- 9.4.3 i). fsim follows the LRM.

-- ==== vhdl_named_aggregate_initializer_length_20261128 ====
-- IEEE 1076-2008 9.3.3.3, 14.4.2.5: a named aggregate without others has
-- the index range of its choices (0 to 2); three elements do not belong to
-- the signal's 4-element subtype: a length mismatch of the initial value.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_named_aggregate_initializer_length_20261128 is
end entity;

architecture sim of vhdl_named_aggregate_initializer_length_20261128 is
  signal s : bit_vector(3 downto 0) := (0 => '1', 1 => '0', 2 => '1');
begin
  process is
  begin
    report to_string(s);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_positional_aggregate_actual_length_20261128 ====
-- IEEE 1076-2008 9.3.3.3, 4.2.2.1, 14.6: a positional aggregate without
-- others has as many elements as associations; the 3-element actual does
-- not belong to the 4-element formal subtype: a length mismatch, not an
-- index without a value. Verified on Vivado xsim 2025.2.1: xelab rejects it
-- (VRFC 10-666 expression has 3 elements; expected 4).
entity vhdl_positional_aggregate_actual_length_20261128 is
end entity;

architecture sim of vhdl_positional_aggregate_actual_length_20261128 is
  procedure p(x : bit_vector(3 downto 0)) is
  begin
    report to_string(x);
  end procedure;
begin
  process is
  begin
    p(('1', '0', '1'));
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_positional_aggregate_assignment_length_20261128 ====
-- IEEE 1076-2008 9.3.3.3, 10.6.2.1: a positional aggregate without others
-- has as many elements as associations; the 3-element value of the variable
-- assignment does not have the 4-element target's length.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_positional_aggregate_assignment_length_20261128 is
end entity;

architecture sim of vhdl_positional_aggregate_assignment_length_20261128 is
begin
  process is
    variable v : bit_vector(3 downto 0);
  begin
    v := ('1', '0', '1');
    report to_string(v);
    report "PASS";
    wait;
  end process;
end architecture;
