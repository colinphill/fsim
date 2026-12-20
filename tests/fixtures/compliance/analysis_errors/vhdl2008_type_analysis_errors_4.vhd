-- fsim-expect: FSIM-VHDL-NAME-009 std=2008 lines=8-23
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=26-44
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=47-62
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 3 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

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
