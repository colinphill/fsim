-- fsim: top=bf_vhdl_string_constant_copy_range(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 6.4.2.2, 9.2.5, 9.3.3.3: in a subprogram, a STRING
-- constant initialized by a copy of an unconstrained formal has the
-- formal's actual's index range, one initialized by a concatenation the
-- range 1 to its length; objects declared with such a constant's range (or
-- reverse range) have it, and an aggregate of OTHERS fills them.
entity bf_vhdl_string_constant_copy_range is
end entity;

architecture sim of bf_vhdl_string_constant_copy_range is
  function b(s : string) return string is
  begin
    return integer'image(s'left) & ":" & integer'image(s'right) & ":"
      & boolean'image(s'ascending) & ":" & s;
  end function;

  procedure check(got, want : string) is
  begin
    assert got = want report "got " & got & " want " & want severity failure;
  end procedure;

  procedure t(s : string; want_k, want_vk, want_rk, want_k2, want_v2 : string) is
    constant k : string := s & "!";
    variable vk : string(k'range) := (others => 'k');
    variable rk : string(k'reverse_range) := (others => 'r');
    constant k2 : string := s;
    variable v2 : string(k2'reverse_range);
  begin
    v2 := (others => 'v');
    check(b(k), want_k);
    check(b(vk), want_vk);
    check(b(rk), want_rk);
    check(b(k2), want_k2);
    check(b(v2), want_v2);
  end procedure;
begin
  process
    variable d : string(9 downto 6) := "wxyz";
  begin
    t("abc", "1:4:true:abc!", "1:4:true:kkkk", "4:1:false:rrrr", "1:3:true:abc",
      "3:1:false:vvv");
    t(d, "1:5:true:wxyz!", "1:5:true:kkkkk", "5:1:false:rrrrr", "9:6:false:wxyz",
      "6:9:true:vvvv");
    report "PASS";
    wait;
  end process;
end architecture;
