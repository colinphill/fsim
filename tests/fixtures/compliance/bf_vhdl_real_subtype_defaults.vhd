-- fsim: top=bf_vhdl_real_subtype_defaults std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An object of a scalar subtype without a default expression has the subtype's left bound
-- (IEEE 1076-2008 6.4.2.3, 6.4.2.4), also a REAL bound given by a generic, a constant's element or
-- a function call.
entity bf_vhdl_real_subtype_defaults_part is
  generic (low : real; first : integer; expected : integer);
end entity;
architecture test of bf_vhdl_real_subtype_defaults_part is
  subtype level is real range low to 90.0;
  subtype number is integer range first to 99;
  type pair is record
    value : level;
    count : number;
  end record;
  signal exact : level;
  signal whole : number;
  signal both : pair;
begin
  process
    variable held : level;
  begin
    assert exact = low and whole = first and held = low and both.value = low and both.count = first
      report "bounds from generics" severity failure;
    assert integer(exact) = expected report "another instance's bound" severity failure;
    wait;
  end process;
end architecture;

entity bf_vhdl_real_subtype_defaults is
end entity;
architecture test of bf_vhdl_real_subtype_defaults is
  function above(x : real) return real is
  begin
    return x + 1.0;
  end function;
  type real_table is array (natural range <>) of real;
  type limits is record
    low : real;
    high : real;
  end record;
  constant table : real_table(1 to 2) := (4.0, 5.0);
  constant given : limits := (6.0, 80.0);
  constant called : real := above(4.0);
  subtype from_call is real range above(2.0) to 9.0;
  subtype from_element is real range table(2) to 90.0;
  subtype from_member is real range given.low to given.high;
  subtype from_constant is real range called to 90.0;
  subtype downward is real range given.high downto given.low;
  impure function elaborated return integer is
  begin
    return 3;
  end function;
  subtype from_impure is integer range elaborated to 90;
  type holder is record
    first : integer;
    second : from_call;
  end record;
  type row is array (1 to 2) of from_call;
  signal a : from_call;
  signal b : from_element;
  signal c : from_member;
  signal d : from_constant;
  signal e : downward;
begin
  parts : for i in 1 to 2 generate
    subtype scaled is real range real(i) to 50.0;
    signal local : scaled;
  begin
    part : entity work.bf_vhdl_real_subtype_defaults_part generic map (real(i) + 2.0, i, i + 2);
    check : assert local = real(i) report "a generate parameter's bound" severity failure;
  end generate;
  computed : entity work.bf_vhdl_real_subtype_defaults_part generic map (above(6.0), integer(above(1.0)), 7);

  process
    variable held : from_call;
    variable whole : from_impure;
    variable inside : holder;
    variable each : row;
  begin
    assert whole = 3 and inside.second = 3.0 and each(2) = 3.0
      report "a function call's bound in a variable" severity failure;
    assert a = 3.0 and held = 3.0 report "a function call's bound" severity failure;
    assert b = 5.0 report "an array element's bound" severity failure;
    assert c = 6.0 report "a record element's bound" severity failure;
    assert d = 5.0 report "a constant's bound" severity failure;
    assert e = 80.0 report "a descending range" severity failure;
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;
