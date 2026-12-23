-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_static_slice std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_string_variable std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_unexecuted std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_array_length_variable_initializer std=2008
-- fsim-expect-text: does not have the length of the object's subtype
-- fsim-expect: FSIM-ELAB-PKG-006 top=vhdl_expanded_name_package_constant_range_20261127 std=2008
-- fsim-expect-text: VHDL package constant 'k' violates its scalar subtype
-- fsim-expect: FSIM-ELAB-VHRANGE-003 top=vhdl_folded_package_instance_member_range_20261127 std=2008
-- fsim-expect-text: the initial value of VHDL object 'k' is outside its subtype's range
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_function_actual_length_20261128 std=2008 only
-- fsim-expect-text: does not have the formal's length
-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_initial_value_length_concatenation_signal_20261126 std=2008
-- fsim-expect-text: does not have the length of the object's subtype
-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_initial_value_length_evaluated_constant_20261126 std=2008
-- fsim-expect-text: does not have the length of the object's subtype
-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_initial_value_length_evaluated_signal_20261126 std=2008
-- fsim-expect-text: does not have the length of the object's subtype
-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_initial_value_length_function_constant_20261126 std=2008
-- fsim-expect-text: does not have the length of the object's subtype
-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_initial_value_length_package_constant_20261126 std=2008
-- fsim-expect-text: does not have the length of the object's subtype
-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_initial_value_length_process_constant_20261126 std=2008
-- fsim-expect-text: does not have the length of the object's subtype
-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_initial_value_length_signal_20261126 std=2008
-- fsim-expect-text: does not have the length of the object's subtype
-- fsim-expect: FSIM-RUN-ASSERT-0001 top=vhdl_port_default_assertion_failure_20261127 std=2008 severity=fatal
-- fsim-expect-text: h wants 4
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_procedure_actual_length_20261128 std=2008 only
-- fsim-expect-text: does not have the formal's length
-- fsim-expect: FSIM-HDL-REPORT top=vhdl_signal_initializer_assertion_error_20261127 std=2008
-- fsim-expect-text: g sees an odd count
-- fsim-expect: FSIM-RUN-ASSERT-0001 top=vhdl_signal_initializer_assertion_failure_20261127 std=2008 severity=fatal
-- fsim-expect-text: f wants 4
-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_variable_initializer_length_only_20261128 std=2008 only
-- fsim-expect-text: does not have the length of the object's subtype
-- fsim-expect: FSIM-ELAB-VHCOMP-007 top=component_default_port_without_formal std=2008 only
-- fsim-expect-text: port profile is incompatible with entity
-- fsim-expect: FSIM-ELAB-VHCOMP-006 top=component_default_generic_without_formal std=2008 only
-- fsim-expect-text: generic profile is incompatible with entity
-- fsim-expect: FSIM-ELAB-VHCOMP-007 top=component_generic_map_default_ports std=2008 only
-- fsim-expect-text: port profile is incompatible with entity
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 19 elaboration error designs, each its own case (run_elaboration_error.cmake).

-- ==== vhdl_array_length_static_slice ====
-- IEEE 1076-2008 8.5, 10.6.2.1: the slice w8(2 downto 0) has 3 elements, not
-- the 4 of the target. Verified on Vivado xsim 2025.2.1: xvhdl accepts,
-- xelab rejects it (VRFC 10-666 expression has 3 elements; expected 4).
entity vhdl_array_length_static_slice is
end entity;

architecture sim of vhdl_array_length_static_slice is
begin
  p : process is
    variable v : bit_vector(3 downto 0);
    variable w8 : bit_vector(7 downto 0) := x"A5";
  begin
    v := w8(2 downto 0);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_array_length_string_variable ====
-- IEEE 1076-2008 10.6.2.1: the value of a variable assignment to an array
-- target has the target's length. A string literal of 3 elements assigned to
-- a BIT_VECTOR(3 downto 0) is an error at elaboration, never resized.
-- Verified on Vivado xsim 2025.2.1: xvhdl accepts, xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_array_length_string_variable is
end entity;

architecture sim of vhdl_array_length_string_variable is
begin
  p : process is
    variable v : bit_vector(3 downto 0);
  begin
    v := "101";
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_array_length_unexecuted ====
-- IEEE 1076-2008 9.3.2, 10.6.2.1 (owner decisions 11-26, refined 12-03): a
-- literal or aggregate of another static length than its constrained target
-- is an error at elaboration even when the statement never runs; other static
-- mismatches in a conditionally executed statement fail when it executes.
-- Verified on Vivado xsim 2025.2.1: xvhdl accepts, xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4); nvc 1.23.1 rejects it at analysis.
entity vhdl_array_length_unexecuted is
end entity;

architecture sim of vhdl_array_length_unexecuted is
begin
  p : process is
    variable v : bit_vector(3 downto 0);
  begin
    if now > 1 ms then
      v := "101";
    end if;
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_array_length_variable_initializer ====
-- IEEE 1076-2008 14.4.2.5, 10.6.2.1: the initial value of a variable of an
-- array subtype has the subtype's length.
-- Verified on Vivado xsim 2025.2.1: xvhdl accepts, xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_array_length_variable_initializer is
end entity;

architecture sim of vhdl_array_length_variable_initializer is
begin
  p : process is
    variable i : bit_vector(3 downto 0) := "101";
  begin
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_expanded_name_package_constant_range_20261127 ====
-- IEEE 1076-2008 14.2, 14.4.2.5, 13.5: a design that names a member of a
-- package depends on the package, and the package is elaborated before the
-- design entity, whether a use clause or an expanded name (8.3) makes the
-- member visible. The constant k of NATURAL takes the value of f, -1, which
-- is outside its subtype: an elaboration error. The architecture names k
-- only as work.<package>.k (it used to print -1; a use clause gave the
-- error). Vivado xsim 2025.2.1 rejects the value of k at elaboration.
package vhdl_expanded_name_package_constant_range_p is
  function f return integer;
  constant k : natural := f;
end package;

package body vhdl_expanded_name_package_constant_range_p is
  function f return integer is
  begin
    return -1;
  end function;
end package body;

entity vhdl_expanded_name_package_constant_range_20261127 is
end entity;

architecture sim of vhdl_expanded_name_package_constant_range_20261127 is
begin
  process
  begin
    report integer'image(work.vhdl_expanded_name_package_constant_range_p.k);
    wait;
  end process;
end architecture;

-- ==== vhdl_folded_package_instance_member_range_20261127 ====
-- IEEE 1076-2008 4.9, 14.2, 14.4.2.5, 13.5: the package instance i is
-- elaborated with its actual N => 1, so its copy of k (a NATURAL) has the
-- initial value -1, outside its subtype: an elaboration error. The
-- architecture names the member only by the expanded name work.i.k (no use
-- clause); the name is static and folded into a literal at analysis, and
-- the architecture still depends on i (13.5), so elaborating it elaborates
-- i (it used to print -1). Vivado xsim 2025.2.1 reports the out-of-range
-- initial value of k when it elaborates the design.
package vhdl_folded_package_instance_member_range_g is
  generic (N : integer := 2);
  constant k : natural := N - 2;
end package;

package vhdl_folded_package_instance_member_range_i is
  new work.vhdl_folded_package_instance_member_range_g generic map (N => 1);

entity vhdl_folded_package_instance_member_range_20261127 is
end entity;

architecture sim of vhdl_folded_package_instance_member_range_20261127 is
begin
  process
  begin
    report integer'image(work.vhdl_folded_package_instance_member_range_i.k);
    wait;
  end process;
end architecture;

-- ==== vhdl_function_actual_length_20261128 ====
-- IEEE 1076-2008 12.5, 4.2.2.1, 14.6: overload resolution does not read
-- array lengths, so f is the function called; the 3-element actual does not
-- belong to the 4-element formal subtype: a length mismatch, not a call
-- matching no overload. Verified on Vivado xsim 2025.2.1: xelab rejects it
-- (VRFC 10-666 expression has 3 elements; expected 4).
entity vhdl_function_actual_length_20261128 is
end entity;

architecture sim of vhdl_function_actual_length_20261128 is
  function f(x : bit_vector(3 downto 0)) return integer is
  begin
    return x'length;
  end function;
begin
  process is
    variable i : integer;
  begin
    i := f("101");
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_initial_value_length_concatenation_signal_20261126 ====
-- IEEE 1076-2008 14.4.2.5, 9.2.5: the default value "1" & "01" of a signal
-- of subtype BIT_VECTOR(3 downto 0) is a 3-element array; the implicit
-- subtype conversion never extends it, so the elaboration of the signal
-- declaration is an error, as for a literal of that length.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666).
entity vhdl_initial_value_length_concatenation_signal_20261126 is
end entity;

architecture sim of vhdl_initial_value_length_concatenation_signal_20261126 is
  signal s : bit_vector(3 downto 0) := "1" & "01";
begin
  p : process is
  begin
    report "s=" & to_string(s);
    wait;
  end process;
end architecture;

-- ==== vhdl_initial_value_length_evaluated_constant_20261126 ====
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

-- ==== vhdl_initial_value_length_evaluated_signal_20261126 ====
-- IEEE 1076-2008 14.4.2.5, 6.4.2.3, 10.6.2.1: the default expression of a
-- signal is evaluated when its declaration is elaborated. ones(3), whose
-- loop builds a 3-element BIT_VECTOR, has no static value here; its value
-- does not have the length of BIT_VECTOR(3 downto 0), so the elaboration is
-- an error (the implicit subtype conversion never extends or truncates the
-- value), not an initializer the elaborator cannot evaluate.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666).
package vhdl_initial_value_length_evaluated_signal_pkg is
  function ones(n : natural) return bit_vector;
end package;

package body vhdl_initial_value_length_evaluated_signal_pkg is
  function ones(n : natural) return bit_vector is
    variable v : bit_vector(n - 1 downto 0);
  begin
    for i in v'range loop
      v(i) := '1';
    end loop;
    return v;
  end function;
end package body;

use work.vhdl_initial_value_length_evaluated_signal_pkg.all;
entity vhdl_initial_value_length_evaluated_signal_20261126 is
end entity;

architecture sim of vhdl_initial_value_length_evaluated_signal_20261126 is
  signal s : bit_vector(3 downto 0) := ones(3);
begin
  p : process is
  begin
    report "s=" & to_string(s) & " length " & integer'image(s'length);
    wait;
  end process;
end architecture;

-- ==== vhdl_initial_value_length_function_constant_20261126 ====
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

-- ==== vhdl_initial_value_length_package_constant_20261126 ====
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

-- ==== vhdl_initial_value_length_process_constant_20261126 ====
-- IEEE 1076-2008 14.4.2.5, 10.6.2.1: the value of a process constant of the
-- array subtype BIT_VECTOR(3 downto 0) has its length; the value of the
-- 3-element constant b3 is an error at elaboration, never extended.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_initial_value_length_process_constant_20261126 is
end entity;

architecture sim of vhdl_initial_value_length_process_constant_20261126 is
  constant b3 : bit_vector(2 downto 0) := "101";
begin
  p : process is
    constant c : bit_vector(3 downto 0) := b3;
  begin
    report "c=" & to_string(c);
    wait;
  end process;
end architecture;

-- ==== vhdl_initial_value_length_signal_20261126 ====
-- IEEE 1076-2008 14.4.2.5, 10.6.2.1: the default value of a signal of the
-- array subtype BIT_VECTOR(3 downto 0) has its length; the 3-element string
-- literal is an error at elaboration, never folded and extended to 4 bits.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_initial_value_length_signal_20261126 is
end entity;

architecture sim of vhdl_initial_value_length_signal_20261126 is
  signal s : bit_vector(3 downto 0) := "101";
begin
  p : process is
  begin
    report "s=" & to_string(s);
    wait;
  end process;
end architecture;

-- ==== vhdl_port_default_assertion_failure_20261127 ====
-- IEEE 1076-2008 14.3.5, 6.5.2, 10.3: elaborating the port q of u evaluates
-- its default expression, the initial value of the driver of q, so h runs
-- and its assertion fails with severity failure. The failure reports as
-- the same assertion at run time and stops elaboration (lead decision
-- 11-27); it used to be dropped and the design elaborated. Vivado xsim
-- 2025.2.1 prints the failure as an elaboration warning and continues.
package vhdl_port_default_assertion_failure_20261127_p is
  function h(n : natural) return bit_vector;
end package;

package body vhdl_port_default_assertion_failure_20261127_p is
  function h(n : natural) return bit_vector is
    variable v : bit_vector(3 downto 0) := (others => '0');
  begin
    for i in 0 to 3 loop
      v(i) := '1';
    end loop;
    assert n = 4 report "h wants 4" severity failure;
    return v;
  end function;
end package body;

use work.vhdl_port_default_assertion_failure_20261127_p.all;
entity vhdl_port_default_assertion_failure_20261127_c is
  port (q : out bit_vector(3 downto 0) := h(3));
end entity;

architecture rtl of vhdl_port_default_assertion_failure_20261127_c is
begin
end architecture;

entity vhdl_port_default_assertion_failure_20261127 is
end entity;

architecture rtl of vhdl_port_default_assertion_failure_20261127 is
  signal s : bit_vector(3 downto 0);
begin
  u : entity work.vhdl_port_default_assertion_failure_20261127_c port map (q => s);
  process
  begin
    report "s=" & to_string(s);
    wait;
  end process;
end architecture;

-- ==== vhdl_procedure_actual_length_20261128 ====
-- IEEE 1076-2008 12.5, 4.2.2.1, 14.6: overload resolution does not read
-- array lengths, so p is the procedure called; the 3-element actual does not
-- belong to the 4-element formal subtype: a length mismatch, not a call
-- matching no overload. Verified on Vivado xsim 2025.2.1: xelab rejects it
-- (VRFC 10-666 expression has 3 elements; expected 4).
entity vhdl_procedure_actual_length_20261128 is
end entity;

architecture sim of vhdl_procedure_actual_length_20261128 is
  procedure p(x : bit_vector(3 downto 0)) is
  begin
    report to_string(x);
  end procedure;
begin
  process is
  begin
    p("101");
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_signal_initializer_assertion_error_20261127 ====
-- IEEE 1076-2008 14.4.2.5, 10.3: elaborating the declaration of v runs g,
-- whose loop leaves an odd count, and its assertion fails with severity
-- error. It reports as the same assertion at run time (the HDL report line
-- with severity error) and stops elaboration (lead decision 11-27); the
-- report used to be dropped and the design elaborated. Vivado xsim
-- 2025.2.1 prints nothing for it and continues.
entity vhdl_signal_initializer_assertion_error_20261127 is
end entity;

architecture rtl of vhdl_signal_initializer_assertion_error_20261127 is
  function g(n : natural) return bit_vector is
    variable v : bit_vector(3 downto 0) := (others => '0');
    variable k : natural := 0;
  begin
    for i in 1 to n loop
      k := k + 1;
      v(i mod 4) := '1';
    end loop;
    assert k mod 2 = 0 report "g sees an odd count" severity error;
    return v;
  end function;
  signal v : bit_vector(3 downto 0) := g(3);
begin
  process
  begin
    report "v=" & to_string(v);
    wait;
  end process;
end architecture;

-- ==== vhdl_signal_initializer_assertion_failure_20261127 ====
-- IEEE 1076-2008 14.4.2.5, 10.3: elaborating the declaration of s
-- evaluates its initial value, so f runs and its assertion fails with
-- severity failure. The failure reports as the same assertion at run time
-- (the run-time diagnostic with the assertion's place and message) and
-- stops elaboration (lead decision 11-27); it used to be FSIM-ELAB-HIR-001
-- "not a bounded integral value". Vivado xsim 2025.2.1 prints the failure
-- as an elaboration warning and continues.
entity vhdl_signal_initializer_assertion_failure_20261127 is
end entity;

architecture rtl of vhdl_signal_initializer_assertion_failure_20261127 is
  function f(n : integer) return integer is
  begin
    assert n = 4 report "f wants 4" severity failure;
    return n;
  end function;
  signal s : integer := f(3);
begin
  process
  begin
    report "s=" & integer'image(s);
    wait;
  end process;
end architecture;

-- ==== vhdl_variable_initializer_length_only_20261128 ====
-- IEEE 1076-2008 14.4.2.5, 6.4.2.3: the initial value of a variable of a
-- constrained array subtype has the subtype's length. The process whose
-- declaration is in error reports that error only, no second error.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_variable_initializer_length_only_20261128 is
end entity;

architecture sim of vhdl_variable_initializer_length_only_20261128 is
begin
  process is
    variable v : bit_vector(3 downto 0) := "101";
  begin
    report to_string(v);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== component_default_port_without_formal ====
-- IEEE 1076-2008 7.3.3: each local port needs a formal of the same simple
-- name; locals are never paired by position.
entity component_default_port_without_formal_sub is
  port (a, b, c : in integer);
end entity;

architecture a of component_default_port_without_formal_sub is
begin
end architecture;

entity component_default_port_without_formal is
end entity;

architecture sim of component_default_port_without_formal is
  component component_default_port_without_formal_sub is
    port (b, a, d : in integer);
  end component;
  signal s1, s2, s3 : integer := 0;
begin
  u : component_default_port_without_formal_sub
    port map (b => s2, a => s1, d => s3);
end architecture;

-- ==== component_default_generic_without_formal ====
-- IEEE 1076-2008 7.3.3: the same for each local generic.
entity component_default_generic_without_formal_sub is
  generic (a, b, c : integer);
end entity;

architecture a of component_default_generic_without_formal_sub is
begin
end architecture;

entity component_default_generic_without_formal is
end entity;

architecture sim of component_default_generic_without_formal is
  component component_default_generic_without_formal_sub is
    generic (b, a, d : integer);
  end component;
begin
  u : component_default_generic_without_formal_sub
    generic map (b => 2, a => 1, d => 3);
end architecture;

-- ==== component_generic_map_default_ports ====
-- IEEE 1076-2008 7.3.3: a binding indication with a generic map aspect only
-- has the default port map aspect, so its local ports need formals of their
-- names.
entity component_generic_map_default_ports_sub is
  generic (g : integer);
  port (a, b : in integer);
end entity;

architecture a of component_generic_map_default_ports_sub is
begin
end architecture;

entity component_generic_map_default_ports is
end entity;

architecture sim of component_generic_map_default_ports is
  component other is
    generic (k : integer);
    port (b, d : in integer);
  end component;
  for u : other use entity work.component_generic_map_default_ports_sub
    generic map (g => k);
  signal s1, s2 : integer := 0;
begin
  u : other generic map (k => 1) port map (b => s2, d => s1);
end architecture;
