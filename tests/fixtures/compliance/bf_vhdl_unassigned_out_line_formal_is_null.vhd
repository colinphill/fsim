-- fsim: top=bf_vhdl_unassigned_out_line_formal_is_null(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A formal of an access type is passed by copy (IEEE 1076-2008 4.2.2.1);
-- one of mode out starts at its subtype's leftmost value, null (6.4.2.3),
-- and an unassigned one copies null back (14.6 b) 5)). LINE is such a type
-- like any other access type.
use std.textio.all;

entity bf_vhdl_unassigned_out_line_formal_is_null is
end entity;

architecture sim of bf_vhdl_unassigned_out_line_formal_is_null is
  type int_ptr is access integer;
  procedure give(n : integer; a : out int_ptr; l : out line) is
  begin
    if n = 1 then
      a := new integer'(3);
      l := new string'("hi");
    end if;
  end procedure;

  procedure seen_null(l : out line; was_null : out boolean) is
  begin
    was_null := l = null;
  end procedure;
begin
  process
    variable a : int_ptr;
    variable l : line;
    variable was_null : boolean;
  begin
    give(1, a, l);
    assert a /= null and l /= null and l.all = "hi" report "assigned" severity failure;
    give(0, a, l);
    assert a = null report "unassigned access formal kept its actual" severity failure;
    assert l = null report "unassigned out line kept its actual" severity failure;
    l := new string'("abc");
    seen_null(l, was_null);
    assert was_null report "an out line formal reads its actual inside" severity failure;
    assert l = null report "out line after the call kept its actual" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
-- nvc 1.x (12-19): keeps each actual (its known deviation from 14.6 b) 5)).
