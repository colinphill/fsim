-- fsim: top=bf_vhdl_forwarded_string_formal_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.2, 6.4.2.2: an unconstrained STRING formal has its
-- actual's index range, and passed on to another subprogram it gives that
-- range to the next formal: a function result with the range of its
-- returned value (9 downto 7 here, not 1 to 3), a variable, a qualified
-- expression, through one and two levels of calls (KF-1217-11).
entity bf_vhdl_forwarded_string_formal_bounds is
end entity;

architecture sim of bf_vhdl_forwarded_string_formal_bounds is
  function bounds(s : string) return string is
  begin
    return integer'image(s'left) & " " & integer'image(s'right) & " " & s;
  end function;
  function f_id(s : string) return string is
  begin
    return s;
  end function;
  function fwd(s : string) return string is
  begin
    return bounds(s);
  end function;
  function fwd2(s : string) return string is
  begin
    return fwd(s);
  end function;
  procedure check(variable got : out boolean; s : string; expected : string) is
  begin
    got := bounds(s) = expected;
  end procedure;
begin
  process
    variable d : string(9 downto 7) := "xyz";
    variable ok : boolean;
  begin
    assert fwd(f_id(d)) = "9 7 xyz" report "fwd(f_id) " & fwd(f_id(d)) severity failure;
    assert fwd2(f_id(d)) = "9 7 xyz" report "fwd2(f_id) " & fwd2(f_id(d)) severity failure;
    assert fwd(d) = "9 7 xyz" report "fwd(d) " & fwd(d) severity failure;
    assert fwd(string'(d)) = "9 7 xyz" report "fwd(qualified) " & fwd(string'(d)) severity failure;
    check(ok, f_id(d), "9 7 xyz");
    assert ok report "procedure forwarding" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
