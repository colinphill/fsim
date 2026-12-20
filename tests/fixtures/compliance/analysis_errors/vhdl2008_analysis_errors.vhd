-- fsim-expect: FSIM-ELAB-VHDLCASE-005 std=2008 lines=25-45
-- fsim-expect: FSIM-ELAB-VHDLCASE-005 std=2008 lines=48-68
-- fsim-expect: FSIM-ELAB-VHACCESS-030 std=2008 lines=71-85
-- fsim-expect: FSIM-ELAB-VHACCESS-030 std=2008 lines=88-95
-- fsim-expect: FSIM-ELAB-VHACCESS-030 std=2008 lines=98-112
-- fsim-expect: FSIM-ELAB-VHBODY-001 std=2008 lines=115-134
-- fsim-expect: FSIM-ELAB-VHACCESS-030 std=2008 lines=137-156
-- fsim-expect: FSIM-ELAB-VHATTR-014 std=2008 lines=159-178
-- fsim-expect: FSIM-ELAB-VHASSIGN-002 std=2008 lines=181-199
-- fsim-expect: FSIM-ELAB-VHASSIGN-003 std=2008 lines=202-220
-- fsim-expect: FSIM-ELAB-VHASSIGN-002 std=2008 lines=223-245
-- fsim-expect: FSIM-ELAB-VHACCESS-030 std=2008 lines=248-288
-- fsim-expect: FSIM-ELAB-VHRANGE-003 std=2008 lines=291-327
-- fsim-expect: FSIM-ELAB-VHBODY-001 std=2008 lines=330-353
-- fsim-expect: FSIM-ELAB-VHARRAY-010 std=2008 lines=356-392
-- fsim-expect: FSIM-ELAB-VHATTR-014 std=2008 lines=395-424
-- fsim-expect: FSIM-ELAB-VHDLCASE-003 std=2008 lines=427-457
-- fsim-expect: FSIM-ELAB-VHFILE-016 std=2008 lines=460-489
-- fsim-expect: FSIM-ELAB-091 std=2008 lines=492-518
-- fsim-expect: FSIM-ELAB-VHBODY-001 std=2008 lines=521-539
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== bf_case_loop_parameter_missing_value ====
-- IEEE 1076-2019 10.9, 10.10: a for-loop parameter's subtype is its
-- locally static discrete range; without OTHERS the choices cover every
-- value of it (3 is not covered). nvc 1.23.1: "missing choice for element 3
-- of type INTEGER range 0 to 3"; Vivado xsim 2025.2.1 accepts it (no check).
entity bf_case_loop_parameter_missing_value is
end entity;

architecture a of bf_case_loop_parameter_missing_value is
begin
  process
    constant C_LAST : natural := 3;
    variable n : natural := 0;
  begin
    for i in 0 to C_LAST loop
      case i is
        when 0 to 2 => n := n + 1;
      end case;
    end loop;
    wait;
  end process;
end architecture;

-- ==== bf_case_loop_parameter_nonstatic_range ====
-- IEEE 1076-2019 10.9, 10.10: a for-loop parameter whose range is not
-- locally static (a generic bound) has a subtype that is not locally
-- static; without OTHERS the choices then cover every value of its type.
entity bf_case_loop_parameter_nonstatic_range is
  generic (G : natural := 2);
end entity;

architecture a of bf_case_loop_parameter_nonstatic_range is
begin
  process
    variable n : natural := 0;
  begin
    for i in 0 to G - 1 loop
      case i is
        when 0 => n := n + 1;
        when 1 => n := n + 2;
      end case;
    end loop;
    wait;
  end process;
end architecture;

-- ==== e5_access_constant_formal_function ====
-- IEEE 1076-2008 4.2.2.1, 6.5.2: a formal parameter of a function with no
-- class is a constant, and an interface constant shall not be of an access
-- type. Vivado xsim 2025.2.1 rejects it at analysis (xvhdl VRFC 10-3337:
-- formal constant 'y' cannot be of a file type or access type).
entity e5_access_constant_formal_function is
end entity;

architecture test of e5_access_constant_formal_function is
  type uap is access bit_vector;
  function g(y : uap) return integer is
  begin
    return 0;
  end function;
begin
end architecture;

-- ==== e5_access_constant_formal_package ====
-- IEEE 1076-2008 6.5.2: an explicit interface constant of a subprogram
-- declared in a package shall not be of an access type. Vivado xsim
-- 2025.2.1 rejects it at analysis (xvhdl VRFC 10-3337: formal constant 'y'
-- cannot be of a file type or access type).
package e5_access_constant_formal_package is
  type uap is access bit_vector;
  procedure p(constant y : in uap);
end package;

-- ==== e5_access_constant_formal_procedure ====
-- IEEE 1076-2008 4.2.2.1, 6.5.2: a formal parameter of mode in with no class
-- is an interface constant, and an interface constant shall not be of an
-- access type (the same rule in 1076-1987 4.3.3, 1993 4.3.2, 2019 6.5.2).
-- Vivado xsim 2025.2.1 rejects it at analysis (xvhdl VRFC 10-3337: formal
-- constant 'y' cannot be of a file type or access type).
entity e5_access_constant_formal_procedure is
end entity;

architecture test of e5_access_constant_formal_procedure is
  type uap is access bit_vector;
  procedure p(y : uap) is
  begin
  end procedure;
begin
end architecture;

-- ==== e5_architecture_overload_without_body ====
-- IEEE 1076-2008 4.2.1, 4.10: a subprogram declared in an architecture has
-- a body there whose profile conforms; Q(INTEGER) has none: the body of
-- Q(BIT), another overload (12.3), does not complete it.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3724).
entity e5_architecture_overload_without_body is
end entity;

architecture a of e5_architecture_overload_without_body is
  procedure q(x : integer);
  procedure q(x : bit) is
  begin
    null;
  end procedure;
begin
  process
  begin
    q('1');
    wait;
  end process;
end architecture;

-- ==== e5_generic_package_access_constant ====
-- IEEE 1076-2008 6.4.2.2, 5.4.1: only a variable can be of an access type;
-- the rule needs no generic value, so the uninstantiated package is checked
-- when it is analyzed (4.7, 4.9).
-- Vivado xsim 2025.2.1 rejects the uninstantiated package too (xvhdl VRFC 10-2366).
package e5_generic_package_access_constant is
  generic (n : integer := 1);
  procedure run;
end package;

package body e5_generic_package_access_constant is
  type cell is record
    x : integer;
  end record;
  type link is access cell;
  constant c : link := null;
  procedure run is
  begin
    null;
  end procedure;
end package body;

-- ==== e5_generic_package_attribute_access ====
-- IEEE 1076-2008 6.7: the type mark of an attribute declaration denotes
-- neither an access type nor a file type; the uninstantiated package is
-- checked when it is analyzed (4.7, 4.9).
-- Vivado xsim 2025.2.1 rejects the uninstantiated package too (xvhdl VRFC 10-8776).
package e5_generic_package_attribute_access is
  generic (n : integer := 1);
  procedure run;
end package;

package body e5_generic_package_attribute_access is
  type cell is record
    x : integer;
  end record;
  type link is access cell;
  attribute a : link;
  procedure run is
  begin
    null;
  end procedure;
end package body;

-- ==== e5_in_mode_signal_parameter_assignment ====
-- IEEE 1076-2008 6.5.2, 10.5.2.1: a signal parameter of mode in is not
-- updated by a signal assignment.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-8825).
entity e5_in_mode_signal_parameter_assignment is
end entity;

architecture a of e5_in_mode_signal_parameter_assignment is
  signal s : bit;
  procedure q(signal x : in bit) is
  begin
    x <= '1';
  end procedure;
begin
  process
  begin
    q(s);
    wait;
  end process;
end architecture;

-- ==== e5_in_mode_variable_parameter_assignment ====
-- IEEE 1076-2008 6.5.2, 10.6.2.1: a variable parameter of mode in is not
-- updated by a variable assignment.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-8825).
entity e5_in_mode_variable_parameter_assignment is
end entity;

architecture a of e5_in_mode_variable_parameter_assignment is
  procedure q(variable x : in integer) is
  begin
    x := 1;
  end procedure;
begin
  process
    variable v : integer;
  begin
    q(v);
    wait;
  end process;
end architecture;

-- ==== e5_in_port_signal_assignment ====
-- IEEE 1076-2008 6.5.2, 10.5.2.1: a port of mode in is not updated by a
-- signal assignment; the element of a record port of mode in neither.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-8825).
package e5_in_port_signal_assignment_types is
  type rec is record
    f : bit;
  end record;
end package;

use work.e5_in_port_signal_assignment_types.all;

entity e5_in_port_signal_assignment is
  port (p : in rec := (f => '0'));
end entity;

architecture a of e5_in_port_signal_assignment is
begin
  process
  begin
    p.f <= '1';
    wait;
  end process;
end architecture;

-- ==== e5_nested_package_body_access_constant ====
-- IEEE 1076-2008 6.4.2.2, 5.4.1: only a variable can be of an access type; a
-- constant of a package body nested in a package body is checked at analysis.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-2366).
package e5_nested_package_body_access_constant is
  procedure run_outer;
end package;

package body e5_nested_package_body_access_constant is
  package inner is
    procedure run;
  end package inner;

  package body inner is
    type cell is record
      x : integer;
    end record;
    type link is access cell;
    constant c : link := null;
    procedure run is
    begin
      null;
    end procedure;
  end package body inner;

  procedure run_outer is
  begin
    inner.run;
  end procedure;
end package body;

entity e5_nested_package_body_access_constant_tb is
end entity;

architecture a of e5_nested_package_body_access_constant_tb is
begin
  process
  begin
    work.e5_nested_package_body_access_constant.run_outer;
    wait;
  end process;
end architecture;

-- ==== e5_nested_package_body_natural_negative ====
-- IEEE 1076-2008 14.4.2, 5.2.1: an initial value belongs to the subtype of
-- the variable; NATURAL excludes -1, in a nested package body as anywhere.
-- Vivado xsim 2025.2.1 rejects it too (xelab VRFC 10-1537).
package e5_nested_package_body_natural_negative is
  procedure run_outer;
end package;

package body e5_nested_package_body_natural_negative is
  package inner_c15 is
    procedure run;
  end package inner_c15;

  package body inner_c15 is
    procedure run is
      variable n : natural := -1;
    begin
      null;
    end procedure;
  end package body inner_c15;

  procedure run_outer is
  begin
    inner_c15.run;
  end procedure;
end package body;

entity e5_nested_package_body_natural_negative_tb is
end entity;

architecture a of e5_nested_package_body_natural_negative_tb is
begin
  process
  begin
    work.e5_nested_package_body_natural_negative.run_outer;
    wait;
  end process;
end architecture;

-- ==== e5_nested_package_body_subprogram_without_body ====
-- IEEE 1076-2008 4.2.1: a subprogram declared in a declarative part has its
-- body in the same declarative part; Q, declared in the body of a package
-- that is itself declared in a package body, has none.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3724).
package e5_nested_package_body_subprogram_without_body is
  procedure x;
end package;

package body e5_nested_package_body_subprogram_without_body is
  package inner_c18 is
    procedure run;
  end package inner_c18;
  package body inner_c18 is
    procedure q;
    procedure run is
    begin
      null;
    end procedure;
  end package body inner_c18;
  procedure x is
  begin
    inner_c18.run;
  end procedure;
end package body;

-- ==== e5_nested_package_body_variable_unconstrained ====
-- IEEE 1076-2008 6.4.2.4: a variable is of a constrained array subtype, in a
-- package body nested in a package body as anywhere (4.8, 4.9).
-- Vivado xsim 2025.2.1 rejects it too (xelab VRFC 10-1547).
package e5_nested_package_body_variable_unconstrained is
  procedure run_outer;
end package;

package body e5_nested_package_body_variable_unconstrained is
  package inner_c20 is
    procedure run;
  end package inner_c20;

  package body inner_c20 is
    procedure run is
      variable v : bit_vector;
    begin
      null;
    end procedure;
  end package body inner_c20;

  procedure run_outer is
  begin
    inner_c20.run;
  end procedure;
end package body;

entity e5_nested_package_body_variable_unconstrained_tb is
end entity;

architecture a of e5_nested_package_body_variable_unconstrained_tb is
begin
  process
  begin
    work.e5_nested_package_body_variable_unconstrained.run_outer;
    wait;
  end process;
end architecture;

-- ==== e5_package_body_attribute_access ====
-- IEEE 1076-2008 6.7: the type mark of an attribute declaration denotes
-- neither an access type nor a file type, in a package body as anywhere.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-8776).
package e5_package_body_attribute_access is
  procedure run;
end package;

package body e5_package_body_attribute_access is
  type cell is record
    x : integer;
  end record;
  type link is access cell;
  attribute a : link;
  procedure run is
  begin
    null;
  end procedure;
end package body;

entity e5_package_body_attribute_access_tb is
end entity;

architecture a of e5_package_body_attribute_access_tb is
begin
  process
  begin
    work.e5_package_body_attribute_access.run;
    wait;
  end process;
end architecture;

-- ==== e5_package_body_case_duplicate ====
-- IEEE 1076-2008 10.9: each value of the expression's subtype is represented
-- once in the choices; a duplicate choice in a package body subprogram is
-- reported at analysis.
-- Vivado xsim 2025.2.1 rejects it too (xelab VRFC 10-3219).
package e5_package_body_case_duplicate is
  procedure run;
end package;

package body e5_package_body_case_duplicate is
  procedure run is
    variable v : integer := 1;
  begin
    case v is
      when 1 => null;
      when 1 => null;
      when others => null;
    end case;
  end procedure;
end package body;

entity e5_package_body_case_duplicate_tb is
end entity;

architecture a of e5_package_body_case_duplicate_tb is
begin
  process
  begin
    work.e5_package_body_case_duplicate.run;
    wait;
  end process;
end architecture;

-- ==== e5_package_body_file_constant_formal ====
-- IEEE 1076-2008 6.5.2: a formal parameter of a file type is of class file;
-- a constant formal of a file type in a package body subprogram is an error.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3337).
package e5_package_body_file_constant_formal is
  procedure run;
end package;

package body e5_package_body_file_constant_formal is
  type ft is file of integer;
  function f(c : ft) return integer is
  begin
    return 0;
  end function;
  procedure run is
  begin
    null;
  end procedure;
end package body;

entity e5_package_body_file_constant_formal_tb is
end entity;

architecture a of e5_package_body_file_constant_formal_tb is
begin
  process
  begin
    work.e5_package_body_file_constant_formal.run;
    wait;
  end process;
end architecture;

-- ==== e5_package_body_negative_exponent ====
-- IEEE 1076-2008 9.2.8: the right operand of ** with an integer left operand
-- is not negative; a locally static negative exponent in a package body
-- subprogram is reported at analysis.
-- Vivado xsim 2025.2.1 rejects it too (xelab VRFC 10-8941).
package e5_package_body_negative_exponent is
  procedure run;
end package;

package body e5_package_body_negative_exponent is
  procedure run is
    variable v : integer;
  begin
    v := 2 ** (-1);
  end procedure;
end package body;

entity e5_package_body_negative_exponent_tb is
end entity;

architecture a of e5_package_body_negative_exponent_tb is
begin
  process
  begin
    work.e5_package_body_negative_exponent.run;
    wait;
  end process;
end architecture;

-- ==== e5_package_body_overload_without_body ====
-- IEEE 1076-2008 4.2.1, 4.10: a subprogram declared in a package body has a
-- body there whose profile conforms; Q(INTEGER) has none: the body of
-- Q(BIT), another overload (12.3), does not complete it.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3724).
package e5_package_body_overload_without_body is
  procedure run;
end package;

package body e5_package_body_overload_without_body is
  procedure q(x : integer);
  procedure q(x : bit) is
  begin
    null;
  end procedure;
  procedure run is
  begin
    q('1');
  end procedure;
end package body;
