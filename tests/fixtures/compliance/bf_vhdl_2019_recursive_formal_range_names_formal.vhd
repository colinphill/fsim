-- fsim: top=bf_vhdl_2019_recursive_formal_range_names_formal(sim) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- A formal whose range names an earlier formal (IEEE 1076-2019 6.5.6.1)
-- has each call's range: a recursive call does not change the caller's
-- (14.6). Its bounds are evaluated once per call, an impure function in
-- them too.
entity bf_vhdl_2019_recursive_formal_range_names_formal is
end entity;

architecture sim of bf_vhdl_2019_recursive_formal_range_names_formal is
  procedure down(n : integer; d : integer; o : out integer range n to 100) is
    variable inner : integer;
  begin
    if d > 0 then
      down(n + 1, d - 1, inner);
    end if;
    o := n;
  end procedure;
  function low_of(n : integer; d : integer; x : integer range n to 1000) return integer is
    variable inner : integer := 0;
  begin
    if d > 0 then
      inner := low_of(n + 1, d - 1, x);
    end if;
    return x'subtype'low * 10 + inner;
  end function;
begin
  process
    variable r : integer;
    variable calls : integer := 0;
    impure function counted(v : integer) return integer is
    begin
      calls := calls + 1;
      return v;
    end function;
    procedure once(n : integer; x : in integer range counted(n) to 100) is
    begin
    end procedure;
  begin
    down(10, 3, r);
    assert r = 10 report "recursive out: " & integer'image(r) severity failure;
    assert low_of(1, 1, 50) = 30 report "recursive 'subtype'low: " & integer'image(low_of(1, 1, 50)) severity failure;
    once(5, 7);
    assert calls = 1 report "bound evaluations: " & integer'image(calls) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
