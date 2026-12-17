-- fsim: top=bf_vhdl_access_string_range(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.4.1, 8.3, 16.2.3: P'RANGE and P'REVERSE_RANGE of an access
-- value P (and of P.all) designating a STRING are the designated object's
-- index range, which its allocator gave it at run time; objects declared
-- with them have that range, and an aggregate of OTHERS fills them.
entity bf_vhdl_access_string_range is
end entity;

architecture sim of bf_vhdl_access_string_range is
  type sp is access string;

  function b(s : string) return string is
  begin
    return integer'image(s'left) & ":" & integer'image(s'right) & ":"
      & boolean'image(s'ascending) & ":" & s;
  end function;

  procedure check(got, want : string) is
  begin
    assert got = want report "got " & got & " want " & want severity failure;
  end procedure;

  procedure t(variable p : inout sp; want_v, want_w, want_a, want_c : string) is
    variable v : string(p'range);
    variable w : string(p'reverse_range) := (others => 'r');
    variable a : string(p.all'range) := (others => 'a');
    variable c : string(p.all'reverse_range);
  begin
    v := p.all;
    c := (others => 'c');
    check(b(v), want_v);
    check(b(w), want_w);
    check(b(a), want_a);
    check(b(c), want_c);
  end procedure;
begin
  process
    variable p : sp;
  begin
    p := new string(9 downto 6);
    p.all := "wxyz";
    t(p, "9:6:false:wxyz", "6:9:true:rrrr", "9:6:false:aaaa", "6:9:true:cccc");
    p := new string'("abc");
    t(p, "1:3:true:abc", "3:1:false:rrr", "1:3:true:aaa", "3:1:false:ccc");
    report "PASS";
    wait;
  end process;
end architecture;
