-- fsim-expect: FSIM-ELAB-VHINIT-002 std=2008 only lines=10-27
-- fsim-expect: FSIM-ELAB-VHINIT-002 std=2008 only lines=30-47
-- fsim-expect: FSIM-ELAB-VHATTR-014 std=2008 lines=50-80
-- fsim-expect: FSIM-ELAB-VHATTR-014 std=2008 lines=83-119
-- fsim-expect: FSIM-ELAB-VHDLCASE-001 std=2008 lines=122-134
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 5 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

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
