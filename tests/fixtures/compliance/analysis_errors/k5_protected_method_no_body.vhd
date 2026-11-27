-- fsim-expect: FSIM-FE-VHDECL-005 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.6.2, 5.6.3, 4.10: each subprogram a protected type
-- declaration declares has a conforming body in the protected type body;
-- ADD's body takes BOOLEAN, the declaration INTEGER.
entity k5_protected_method_no_body is
end entity;
architecture rtl of k5_protected_method_no_body is
  type counter is protected
    procedure add(value : integer);
  end protected counter;
  type counter is protected body
    procedure add(value : boolean) is
    begin
      null;
    end procedure;
  end protected body counter;
begin
end architecture;
