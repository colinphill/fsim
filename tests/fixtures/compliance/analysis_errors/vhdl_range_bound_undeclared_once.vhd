-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 12.3: the bound NO_SUCH_BOUND of the integer type
-- definition has no visible declaration; the one name is reported once,
-- though the type's range is kept both in its declaration's subtype
-- indication and in its type definition.
entity vhdl_range_bound_undeclared_once is
end entity;

architecture a of vhdl_range_bound_undeclared_once is
  type t is range 0 to no_such_bound;
begin
end architecture;
