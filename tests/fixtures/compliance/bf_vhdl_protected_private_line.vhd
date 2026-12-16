-- fsim: top=bf_vhdl_protected_private_line(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.4, 6.4.2.4: a protected type's private LINE variable
-- without an initial value is null: TEXTIO's first WRITE through it gives
-- exactly the text written (no leading characters), in every object of
-- the type.
use std.textio.all;

entity bf_vhdl_protected_private_line is
end entity;

architecture sim of bf_vhdl_protected_private_line is
  type p_t is protected
    procedure note(s : string);
    impure function is_null return boolean;
    impure function show return string;
  end protected;
  type p_t is protected body
    variable l : line;
    procedure note(s : string) is
    begin
      write(l, s);
    end procedure;
    impure function is_null return boolean is
    begin
      return l = null;
    end function;
    impure function show return string is
    begin
      if l = null then
        return "<null>";
      end if;
      return l.all;
    end function;
  end protected body;
  shared variable p, q : p_t;
begin
  process
    variable ok : boolean := true;
  begin
    ok := ok and p.is_null and p.show = "<null>";
    p.note("ab");
    ok := ok and p.show = "ab" and not p.is_null;
    p.note("cd");
    ok := ok and p.show = "abcd";
    q.note("xyz");
    ok := ok and q.show = "xyz" and p.show = "abcd";
    if ok then
      report "PASS";
    else
      report "FAIL p=[" & p.show & "] q=[" & q.show & "]";
    end if;
    wait;
  end process;
end architecture;
