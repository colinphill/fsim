-- fsim-expect: FSIM-ELAB-VHALIAS-005 std=2008 lines=14-31
-- fsim-expect: FSIM-ELAB-VHALIAS-005 std=2008 lines=34-63
-- fsim-expect: FSIM-ELAB-VHALIAS-005 std=2008 lines=66-87
-- fsim-expect: FSIM-ELAB-VHALIAS-003 std=2008 lines=90-107
-- fsim-expect: FSIM-ELAB-VHINIT-002 std=2008 only lines=110-127
-- fsim-expect: FSIM-ELAB-VHINIT-002 std=2008 only lines=130-147
-- fsim-expect: FSIM-ELAB-VHATTR-014 std=2008 lines=150-180
-- fsim-expect: FSIM-ELAB-VHATTR-014 std=2008 lines=183-219
-- fsim-expect: FSIM-ELAB-VHDLCASE-001 std=2008 lines=222-234
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 9 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== bf_vhdl_alias_name_dereference ====
-- IEEE 1076-2008 6.6.2 c), 8.1: the name an object alias aliases is a static
-- name; a name that dereferences an access value (PTR.ALL, 8.3) is none.
-- nvc 1.16 "aliased name is not static"; Vivado xsim 2025.2.1 VRFC 10-8737
-- "alias object must be a static name".
entity bf_vhdl_alias_name_dereference is
end entity;

architecture test of bf_vhdl_alias_name_dereference is
  type ptr_t is access string;
begin
  process
    variable ptr : ptr_t := new string'("abcd");
    alias x : string is ptr.all;
  begin
    report "x " & x;
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_alias_name_formal_attribute_constant ====
-- IEEE 1076-2008 6.6.2 c), 8.1: the name an object alias aliases is a static
-- name. A constant declared in a subprogram is elaborated with each call
-- (14.6), so it is no globally static primary (9.4.3), and it is locally
-- static only when its initial value is (9.4.2 b)): V'HIGH of an
-- unconstrained formal is not, its subtype being the actual's (9.4.2 l),
-- 4.2.2.2). (Audit r44 F5: accepted.) nvc 1.16 "aliased name is not
-- static"; Vivado xsim 2025.2.1 VRFC 10-8737 "alias object must be a static
-- name".
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_alias_name_formal_attribute_constant is
end entity;

architecture test of bf_vhdl_alias_name_formal_attribute_constant is
  function high_element(v : std_logic_vector) return std_logic is
    constant hi : integer := v'high;
    alias x : std_logic is v(hi);
  begin
    return x;
  end function;
  signal s : std_logic_vector(7 downto 0) := x"A5";
begin
  process
  begin
    wait for 1 ns;
    report std_logic'image(high_element(s));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_alias_name_formal_index ====
-- IEEE 1076-2008 6.6.2 c), 8.1, 9.4.3, 14.6: the name an object alias
-- aliases is a static name, each index in it a static expression. A formal
-- of a subprogram is dynamically elaborated: no globally static primary, nor
-- a locally static one, so V(K) is no static name. (Audit r43: accepted,
-- the element chosen at each use.) nvc 1.16 "aliased name is not static";
-- Vivado xsim 2025.2.1 VRFC 10-8737 "alias object must be a static name".
entity bf_vhdl_alias_name_formal_index is
end entity;

architecture test of bf_vhdl_alias_name_formal_index is
  procedure p(constant v : in string; constant k : in integer) is
    alias e : character is v(k);
  begin
    report "e " & e;
  end procedure;
begin
  process
  begin
    p("abcd", 2);
    wait;
  end process;
end architecture;

-- ==== vb3b_alias_object_element_mismatch ====
-- IEEE 1076-2008 6.6.2 c) 2), 14.4.2.6: the view an object alias's subtype
-- indication specifies includes a matching element for each element of the
-- object; bit_vector(1 to 3) has three elements for the two of S.
-- Vivado xsim 2025.2.1: VRFC 10-8738 "alias target name does not have the
-- same number of elements as the alias subtype".
entity vb3b_alias_object_element_mismatch is
end entity;

architecture test of vb3b_alias_object_element_mismatch is
  signal s : bit_vector(1 to 2) := "01";
  alias a : bit_vector(1 to 3) is s;
begin
  process
  begin
    report "elaborated";
    wait;
  end process;
end architecture;

-- ==== vhdl_positional_aggregate_initializer_length_20261128 ====
-- IEEE 1076-2008 9.3.3.3, 14.4.2.5: a positional aggregate without others
-- has as many elements as associations; three elements do not belong to the
-- signal's 4-element subtype: a length mismatch of the initial value, not an
-- index without a value. Verified on Vivado xsim 2025.2.1: xelab rejects it
-- (VRFC 10-666 expression has 3 elements; expected 4).
entity vhdl_positional_aggregate_initializer_length_20261128 is
end entity;

architecture sim of vhdl_positional_aggregate_initializer_length_20261128 is
  signal s : bit_vector(3 downto 0) := ('1', '0', '1');
begin
  process is
  begin
    report to_string(s);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_positional_aggregate_long_initializer_20261128 ====
-- IEEE 1076-2008 9.3.3.3, 14.4.2.5: a positional aggregate without others
-- has as many elements as associations; five elements do not belong to the
-- variable's 4-element subtype: a length mismatch of the initial value.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666
-- expression has 5 elements; expected 4).
entity vhdl_positional_aggregate_long_initializer_20261128 is
end entity;

architecture sim of vhdl_positional_aggregate_long_initializer_20261128 is
begin
  process is
    variable v : bit_vector(3 downto 0) := ('1', '0', '1', '1', '0');
  begin
    report to_string(v);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_protected_body_attribute_access_architecture ====
-- IEEE 1076-2008 5.6.3, 6.7: a protected type body may declare attributes,
-- and the type mark of an attribute declaration denotes neither an access
-- type nor a file type, in the body of a protected type declared in an
-- architecture as anywhere.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-8776).
entity vhdl_protected_body_attribute_access_architecture is
end entity;

architecture test of vhdl_protected_body_attribute_access_architecture is
  type cell is record
    x : integer;
  end record;
  type link is access cell;
  type pt is protected
    procedure run;
  end protected;
  type pt is protected body
    attribute a : link;
    procedure run is
    begin
      null;
    end procedure;
  end protected body;
begin
  process
    variable o : pt;
  begin
    o.run;
    wait;
  end process;
end architecture;

-- ==== vhdl_protected_body_attribute_access_package ====
-- IEEE 1076-2008 5.6.3, 6.7: a protected type body may declare attributes,
-- and the type mark of an attribute declaration denotes neither an access
-- type nor a file type, in the body of a protected type of a package body
-- as anywhere.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-8776).
package vhdl_protected_body_attribute_access_package is
  type pt is protected
    procedure run;
  end protected;
end package;

package body vhdl_protected_body_attribute_access_package is
  type pt is protected body
    type cell is record
      x : integer;
    end record;
    type link is access cell;
    attribute a : link;
    procedure run is
    begin
      null;
    end procedure;
  end protected body;
end package body;

entity vhdl_protected_body_attribute_access_package_tb is
end entity;

architecture test of vhdl_protected_body_attribute_access_package_tb is
begin
  process
    variable o : work.vhdl_protected_body_attribute_access_package.pt;
  begin
    o.run;
    wait;
  end process;
end architecture;

-- ==== vhdl_selected_assignment_choice_signal ====
-- IEEE 1076-2008 11.6, 10.5.4, 10.9: a selected signal assignment is
-- equivalent to a case statement, whose choices are locally static; the
-- choice V + 1 reads the signal V.
entity vhdl_selected_assignment_choice_signal is
end entity;

architecture a of vhdl_selected_assignment_choice_signal is
  signal s : integer := 3;
  signal v : integer := 2;
  signal o : integer;
begin
  with s select o <= 1 when v + 1, 0 when others;
end architecture;
