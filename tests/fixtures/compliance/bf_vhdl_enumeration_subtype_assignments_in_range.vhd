-- fsim: top=bf_vhdl_enumeration_subtype_assignments_in_range(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Values inside an enumeration subtype's range are assigned without error
-- (IEEE 1076-2008 10.6.2.1) to variables, out and inout formals and
-- subprogram locals, for user, CHARACTER, BIT and BOOLEAN subtypes, with
-- ascending, descending, generic and one-value ranges.
entity bf_vhdl_enumeration_subtype_assignments_in_range is
  generic (gl : character := 'c');
end entity;

architecture sim of bf_vhdl_enumeration_subtype_assignments_in_range is
  type col is (red, green, blue, black, white);
  subtype sc is col range green to black;
  subtype dc is col range black downto blue;
  subtype one is col range white to white;
  subtype gch is character range gl to 'z';
  procedure step(o : out sc; io : inout dc; w : col) is
  begin
    o := w;
    io := col'pred(io);
  end procedure;
  function last(w : character) return gch is
    variable x : gch := 'z';
  begin
    x := w;
    return x;
  end function;
begin
  process
    variable a : sc;
    variable d : dc := black;
    variable o : one;
    variable b : bit range '1' to '1' := '1';
    variable t : boolean range true to true := true;
    variable c : character range 'a' to 'f' := 'a';
  begin
    for i in sc loop
      a := i;
    end loop;
    step(a, d, blue);
    assert a = blue and d = blue report "formals" severity failure;
    o := white;
    b := '1';
    t := true;
    c := 'f';
    assert last('q') = 'q' report "generic range" severity failure;
    assert a = blue and o = white and b = '1' and t and c = 'f'
      report "values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
