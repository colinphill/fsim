-- fsim: top=bf_vhdl_string_attribute_range_actual(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.2, 5.3.2.2, 16.2.3: an object declared with the range
-- (or the reverse range) of an out, inout or in STRING formal has that
-- formal's direction, and passing it to another unconstrained STRING formal
-- passes those bounds: `string(o'range)` of an ascending actual ascends,
-- `string(o'reverse_range)` of a descending actual ascends. So does an alias
-- with such a subtype indication (6.6.2), and an object declared with the
-- alias's range.
entity bf_vhdl_string_attribute_range_actual is
end entity;

architecture sim of bf_vhdl_string_attribute_range_actual is
  function b(s : string) return string is
  begin
    return integer'image(s'left) & ":" & integer'image(s'right) & ":"
      & boolean'image(s'ascending) & ":" & s;
  end function;

  procedure check(got, want : string) is
  begin
    assert got = want report "got " & got & " want " & want severity failure;
  end procedure;

  procedure p(s : in string; o : out string; w_want, z_want : string) is
    variable w : string(o'range);
    variable z : string(o'reverse_range);
  begin
    for i in o'range loop
      w(i) := character'val(character'pos('a') + i);
      z(i) := character'val(character'pos('A') + i);
    end loop;
    check(b(w), w_want);
    check(b(z), z_want);
    o := w;
  end procedure;

  procedure q(o : inout string; want : string) is
    variable w : string(o'range);
  begin
    w := o;
    check(b(w), want);
  end procedure;

  procedure r(s : in string; want : string) is
    variable w : string(s'reverse_range);
  begin
    w := s;
    check(b(w), want);
  end procedure;
  procedure c(s : string; want : string) is
    alias a3 : string(s'range) is s;
    alias a4 : string(s'reverse_range) is s;
    variable q : string(a3'range) := s;
    variable z : string(a4'range);
  begin
    z := s;
    check(b(a3) & "|" & b(a4) & "|" & b(q) & "|" & b(z), want);
  end procedure;
begin
  process
    variable pa : string(1 to 6) := "abcdef";
    variable o1 : string(2 to 4);
    variable o2 : string(5 downto 2);
  begin
    p(pa, o1, "2:4:true:cde", "4:2:false:EDC");
    p(pa, o2, "5:2:false:fedc", "2:5:true:CDEF");
    q(o1, "2:4:true:cde");
    q(o2, "5:2:false:fedc");
    r(o1, "4:2:false:cde");
    r(o2, "2:5:true:fedc");
    c(pa, "1:6:true:abcdef|6:1:false:abcdef|1:6:true:abcdef|6:1:false:abcdef");
    c(o2, "5:2:false:fedc|2:5:true:fedc|5:2:false:fedc|2:5:true:fedc");
    report "PASS";
    wait;
  end process;
end architecture;
