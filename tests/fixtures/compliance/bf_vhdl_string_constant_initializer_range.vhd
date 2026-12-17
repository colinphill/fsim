-- fsim: top=bf_vhdl_string_constant_initializer_range(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 6.4.2.2, 8.5, 9.3.5, 9.3.6: a STRING constant of
-- the unconstrained subtype has its initial value's index range: a qualified
-- expression's or a conversion to STRING's is its operand's, a slice's is its
-- discrete range, and another constant's is that constant's (not 1 to its
-- length). Objects declared
-- with its range, and an unconstrained formal it is passed to, have it.
entity bf_vhdl_string_constant_initializer_range is
end entity;

architecture sim of bf_vhdl_string_constant_initializer_range is
  function b(s : string) return string is
  begin
    return integer'image(s'left) & ":" & integer'image(s'right) & ":"
      & boolean'image(s'ascending);
  end function;

  procedure check(got, want : string) is
  begin
    assert got = want report "got " & got & " want " & want severity failure;
  end procedure;

  constant ck : string(2 to 4) := "elb";
  constant cd : string(4 downto 2) := "dcb";
  -- Null ranges: a copy has the original's (audit r22 R22-P5).
  constant cn : string(5 to 4) := "";
  constant cnd : string(4 downto 5) := "";
  constant kn : string := cn;
  constant knd : string := cnd;

  procedure t(x : string; want_x : string) is
    constant kq : string := string'(x);
    constant kc : string := string(x);
    constant kk : string := ck;
    constant kd : string := cd;
    variable vd : string(kd'range) := "abc";
    constant ks : string := x(x'range);
    variable vs : string(ks'range);
    variable vq : string(kq'range);
    variable vc : string(kc'reverse_range) := (others => 'c');
    variable vk : string(kk'range) := (others => 'k');
  begin
    check(b(kq), want_x);
    check(integer'image(kq'left) & ":" & integer'image(kq'right), want_x(1 to 3));
    check(b(kc), want_x);
    check(b(vq), want_x);
    check(b(ks), want_x);
    check(b(vs), want_x);
    check(b(kk), "2:4:true");
    check(integer'image(kk'left), "2");
    check(b(vk), "2:4:true");
    assert vk = "kkk" report "vk value" severity failure;
    vk := (others => 'q');
    assert vk = "qqq" report "vk assignment" severity failure;
    vd := (others => 'd');
    check(b(vd), "4:2:false");
    assert vd = "ddd" report "vd assignment" severity failure;
    assert vc'left = x'right and vc'right = x'left report "vc range" severity failure;
  end procedure;
begin
  process
    variable d : string(9 downto 6) := "wxyz";
    variable vn : string(kn'range) := (others => 'n');
    variable vnd : string(knd'range) := (others => 'n');
  begin
    check(b(vn), "5:4:true");
    check(b(vnd), "4:5:false");
    vn := (others => 'm');
    vnd := (others => 'm');
    assert vn'length = 0 and vnd'length = 0 report "null lengths" severity failure;
    t(d, "9:6:false");
    t("abc", "1:3:true");
    report "PASS";
    wait;
  end process;
end architecture;
