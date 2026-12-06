-- fsim: top=bf_uvvm_alias_same_entity_visible(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A type and an alias of that type made potentially visible by two use
-- clauses (UVVM axistream: `use work.transaction_pkg.all;` with type
-- t_operation and `use work.vvc_cmd_pkg.all;` with `alias t_operation is
-- work.transaction_pkg.t_operation;`). Both declarations denote the same
-- named entity, so the name is legal (IEEE 1076-2008 12.3: "all visible
-- declarations denote the same named entity") and denotes the type; 12.4 c)
-- is not applied to them (owner 12-04). Declarations of different entities
-- with one designator stay ambiguous (FSIM-VHDL-NAME-002).
-- Vivado xsim 2025.2.1 passes. nvc 1.23.1 accepts the type pair but rejects
-- the constant and its object alias ("multiple conflicting visible
-- declarations of C_DEPTH"), although they denote the same object (6.6.2).
package bf_uvvm_alias_same_entity_types is
  type t_operation is (NO_OPERATION, WRITE_OP, READ_OP);
  constant C_DEPTH : natural := 4;
end package;

use work.bf_uvvm_alias_same_entity_types.all;
package bf_uvvm_alias_same_entity_cmds is
  alias t_operation is work.bf_uvvm_alias_same_entity_types.t_operation;
  alias C_DEPTH is work.bf_uvvm_alias_same_entity_types.C_DEPTH;
end package;

use work.bf_uvvm_alias_same_entity_cmds.all;
use work.bf_uvvm_alias_same_entity_types.all;
entity bf_uvvm_alias_same_entity_visible is
end entity;

architecture t of bf_uvvm_alias_same_entity_visible is
  type t_ops is array (0 to C_DEPTH - 1) of t_operation;
begin
  process
    variable v   : t_operation := WRITE_OP;
    variable ops : t_ops       := (others => READ_OP);
  begin
    assert t_operation'image(v) = "write_op" and t_operation'pos(v) = 1
      report "FAIL: type through both use clauses" severity failure;
    assert ops'length = 4 and ops(3) = READ_OP
      report "FAIL: constant through both use clauses" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
