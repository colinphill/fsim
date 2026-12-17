-- fsim: top=bf_vhdl_string_formal_range_local(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.2, 5.3.2.2, 16.2.3: a local STRING declared with
-- the range (or the reverse range) of an unconstrained STRING formal has the
-- actual's direction: for a descending actual, `string(s'range)` descends
-- and `string(s'reverse_range)` ascends, with the actual's length, also
-- when initialized from an aggregate of others.
entity bf_vhdl_string_formal_range_local is
end entity;

architecture sim of bf_vhdl_string_formal_range_local is
  function f(s : string) return string is
    variable q : string(s'reverse_range);
  begin
    for i in s'range loop
      q(i) := s(i);
    end loop;
    return q;
  end function;

  function g(s : string) return string is
    variable q : string(s'range);
  begin
    assert q'left = s'left and q'right = s'right and q'length = s'length
      report "g range" severity failure;
    for i in s'range loop
      q(i) := s(i);
    end loop;
    q(q'left) := '<';
    q(q'right) := '>';
    return q;
  end function;

  -- Initialized from an aggregate whose length is the local's: the
  -- actual's, in either direction (9.3.3.3).
  function dots(s : string) return string is
    variable u : string(s'range) := (others => '.');
    variable r : string(s'reverse_range) := (others => '-');
  begin
    assert u'length = s'length and r'length = s'length
      and u'left = s'left and r'left = s'right report "dots range" severity failure;
    u(u'left) := 'L';
    r(r'right) := 'R';
    return u & r;
  end function;
begin
  process
    variable p : string(1 to 6) := "abcdef";
    variable d : string(9 downto 4) := "ghijkl";
  begin
    assert g(p) = "<bcde>" and g(d) = "<hijk>" and g(p(2 to 4)) = "<c>"
      and g(d(8 downto 6)) = "<i>" report "g" severity failure;
    assert f(p) = "fedcba" and f(d) = "lkjihg" and f(p(2 to 4)) = "dcb"
      and f(d(8 downto 6)) = "jih" and f("xyz") = "zyx" report "f" severity failure;
    assert dots(p) = "L.....-----R" and dots(d) = "L.....-----R"
      and dots(p(2 to 3)) = "L.-R" and dots(d(8 downto 8)) = "LR" report "dots" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
