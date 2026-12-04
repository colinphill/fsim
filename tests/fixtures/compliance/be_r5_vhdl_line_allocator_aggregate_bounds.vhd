-- fsim: top=be_r5_vhdl_line_allocator_aggregate_bounds(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.3, 9.3.7: the object an allocator `new
-- string'(5 to 7 => 'q')` creates has the index range of the aggregate's
-- choices, 5 to 7, also for a LINE; a STRING formal given such an aggregate
-- has the same range (gate BE R5, C12). nvc 1.23.1 and Vivado xsim 2025.2.1
-- print PASS.
use std.textio.all;
entity be_r5_vhdl_line_allocator_aggregate_bounds is end entity;
architecture a of be_r5_vhdl_line_allocator_aggregate_bounds is
  function left_of(s : string) return integer is
  begin
    return s'left;
  end function;
begin
  process
    variable l : line;
  begin
    l := new string'(5 to 7 => 'q');
    assert l'left = 5 and l'right = 7 and l.all = "qqq"
      report "line bounds " & integer'image(l'left) severity failure;
    deallocate(l);
    l := new string'(2 => 'a', 3 => 'b');
    assert l'left = 2 and l'right = 3 and l.all = "ab"
      report "positional named bounds" severity failure;
    assert left_of((4 to 6 => 'z')) = 4 report "formal bounds" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
