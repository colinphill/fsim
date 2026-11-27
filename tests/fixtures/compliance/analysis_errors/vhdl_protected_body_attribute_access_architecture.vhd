-- fsim-expect: FSIM-ELAB-VHATTR-014 std=2008
-- SPDX-License-Identifier: Apache-2.0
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
