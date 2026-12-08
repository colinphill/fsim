-- fsim-expect: FSIM-VHDL-NAME-006 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.3, 12.4 a): the name of a design unit is visible from
-- after its reserved word `is` and its immediate scope encloses the unit, so
-- in entity NATURAL the name NATURAL denotes the entity: STD.STANDARD's
-- subtype NATURAL, only potentially visible through the implicit use clause,
-- is hidden by that homograph, and the type mark denotes no type (6.3).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 refuse it.
entity natural is
end entity;

architecture a of natural is
  signal s : natural;
begin
end architecture;
