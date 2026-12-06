-- fsim: top=bf_uvvm_type_alias_literals_same(t) std=2008 with=bf_uvvm_type_alias_literals_pkg.vhd.in
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.3: a nonobject alias whose name denotes an enumeration
-- (physical) type implicitly declares an alias of each literal (unit) and of
-- each predefined operation of the type, immediately after it. Here the
-- aliased types are declared in another source (UVVM vvc_cmd_pkg: `alias
-- t_operation is work.transaction_pkg.t_operation;`), and a unit that uses
-- only the alias's package sees the literals through it; AWAIT_DONE is also
-- a literal of another visible type, so the formal's type selects (12.5).
-- The companion source is compiled in the same compile, ahead of this one.
-- nvc 1.23.1 passes all but the units: it does not declare the 6.6.3 d)
-- unit aliases (TICK, TOCK: "is not a physical unit"); without the t_span
-- lines it passes. Vivado xsim 2025.2.1 declares neither the d) unit nor the
-- e) operation aliases ("found '0' definitions of operator ="). fsim follows
-- the LRM (IEEE 1076-2008 6.6.3 c), d), e)).
package bf_uvvm_type_alias_literals_same_alias is
  alias t_op is work.bf_uvvm_type_alias_ops.t_op;
  alias t_span is work.bf_uvvm_type_alias_ops.t_span;
  -- Names after the alias in its own package see the implicit aliases.
  constant C_FIRST : t_op := WRITE_OP;
end package;

use work.bf_uvvm_type_alias_cmds.all;
use work.bf_uvvm_type_alias_literals_same_alias.all;
package bf_uvvm_type_alias_literals_same_user is
  procedure pos_of(constant o : in t_op; variable r : out integer);
end package;

package body bf_uvvm_type_alias_literals_same_user is
  procedure pos_of(constant o : in t_op; variable r : out integer) is
  begin
    r := t_op'pos(o);
  end procedure;
end package body;

use work.bf_uvvm_type_alias_cmds.all;
use work.bf_uvvm_type_alias_literals_same_alias.all;
use work.bf_uvvm_type_alias_literals_same_user.all;
entity bf_uvvm_type_alias_literals_same is
end entity;

architecture t of bf_uvvm_type_alias_literals_same is
begin
  process
    variable r    : integer;
    variable v    : t_op   := AWAIT_DONE;
    variable c    : t_cmd  := AWAIT_DONE;
    variable span : t_span := 3 tock;
  begin
    pos_of(AWAIT_DONE, r);
    assert r = 2 report "FAIL: overloaded literal by the formal" severity failure;
    assert v = AWAIT_DONE and v /= WRITE_OP and C_FIRST < v
      report "FAIL: literals and operations through the alias" severity failure;
    assert c = AWAIT_DONE report "FAIL: the other type's literal" severity failure;
    assert span = 30 tick and span > tock
      report "FAIL: units through the alias" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
