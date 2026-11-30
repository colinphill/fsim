-- fsim-expect: FSIM-VHDL-PSL-020 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
-- A verification unit bound to a design module instance (a hierarchical HDL
-- name with a path separator, IEEE 1850-2010 7.2 Syntax 7-9) is not
-- supported; one bound to an entity or an entity and architecture is.
entity m45_psl_vunit_instance_binding is
end entity;

architecture test of m45_psl_vunit_instance_binding is
  signal clk : bit := '0';
begin
end architecture;

-- psl vunit by_instance (m45_psl_vunit_instance_binding.u1) {
-- psl   default clock is rising_edge(clk);
-- psl   never : assert always (clk = '0');
-- psl }
