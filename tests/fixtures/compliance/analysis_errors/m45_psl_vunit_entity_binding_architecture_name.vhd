-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
-- A verification unit bound to an entity (`vunit v (e)`) references the
-- names visible in the entity (IEEE 1850-2010 7.2, 7.2.1, 9.2): a signal
-- declared in an architecture of the entity is not one of them (F-K-V153).
entity m45_psl_vunit_entity_binding_architecture_name is
  port (clk : in bit);
end entity;

architecture test of m45_psl_vunit_entity_binding_architecture_name is
  signal inner : bit := '0';
begin
end architecture;

-- psl vunit entity_only (m45_psl_vunit_entity_binding_architecture_name) {
-- psl   default clock is rising_edge(clk);
-- psl   never : assert always (inner = '0');
-- psl }
