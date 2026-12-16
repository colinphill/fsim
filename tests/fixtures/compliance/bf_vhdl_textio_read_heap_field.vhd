-- fsim: top=bf_vhdl_textio_read_heap_field(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.4, 8.3: TEXTIO READ into a field reached through an
-- access value (`p.k`, `p.all.k`) writes the designated record's field;
-- the access value is unchanged.
use std.textio.all;

entity bf_vhdl_textio_read_heap_field is
end entity;

architecture sim of bf_vhdl_textio_read_heap_field is
  type rec is record
    k : integer;
    b : boolean;
  end record;
  type rec_ptr is access rec;
begin
  process
    variable p : rec_ptr;
    variable q : rec_ptr;
    variable l : line;
    variable ok : boolean := true;
  begin
    p := new rec'(1, false);
    q := p;
    write(l, string'("11 TRUE 25"));
    read(l, p.k);
    ok := ok and p.k = 11 and q.k = 11;
    read(l, p.b);
    ok := ok and p.b;
    read(l, p.all.k);
    ok := ok and q.k = 25;
    deallocate(l);
    deallocate(p);
    if ok then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;
