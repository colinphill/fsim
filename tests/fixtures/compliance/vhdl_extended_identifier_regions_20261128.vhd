-- fsim: top=vhdl_extended_identifier_regions_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4.3: an extended identifier is distinct from every
-- basic identifier and from every extended identifier of another letter
-- case, so declarations of s, \s\ and \S\ in one declarative region are not
-- homographs (12.3) and each name denotes the declaration of the
-- identifier it writes (12.4). Forms: three signals s, \S\ and \s\ of one
-- architecture (each driven and read), generics g and \G\, an entity
-- generic \g\ beside a port g, a block signal \s\ beside the architecture
-- s, a function \f\ beside a constant f, a type \word\ beside a signal word,
-- a generate statement labelled \gen\ with parameter \k\ beside a signal
-- gen and a constant k, and a record aggregate choice \F\ (9.3.3.2) naming
-- the only element \F\ of a record type beside the constant f. One
-- assertion per form. Vivado xsim 2025.2.1 passes every check.
entity vhdl_extended_identifier_regions_child_20261128 is
  generic (\g\ : integer := 5);
  port (g : in integer := 3; o : out integer);
end entity;

architecture sim of vhdl_extended_identifier_regions_child_20261128 is
begin
  o <= g * 10 + \g\;
end architecture;

entity vhdl_extended_identifier_regions_20261128 is
  generic (g : integer := 3; \G\ : integer := 5);
end entity;

architecture sim of vhdl_extended_identifier_regions_20261128 is
  signal s : bit := '0';
  signal \S\ : bit := '1';
  signal \s\ : bit := '0';
  constant f : integer := 1;
  function \f\(v : integer) return integer is
  begin
    return v + 10;
  end function;
  type \word\ is range 0 to 99;
  signal word : integer := 4;
  signal gen : integer := 6;
  constant k : integer := 100;
  type sums_t is array (0 to 1) of integer;
  signal sums : sums_t;
  signal child_o : integer;
  type erec_t is record
    \F\ : integer;
  end record;
  constant ev : erec_t := (\F\ => 9);
  signal block_seen : bit;
begin
  child : entity work.vhdl_extended_identifier_regions_child_20261128
    generic map (\g\ => 2)
    port map (g => 4, o => child_o);

  b : block
    signal \s\ : bit := '1';
  begin
    block_seen <= \s\;
  end block;

  \gen\ : for \k\ in 0 to 1 generate
    sums(\k\) <= \k\ + k + gen;
  end generate;

  process
    variable w : \word\ := 42;
  begin
    s <= '1';
    \s\ <= '0';
    \S\ <= '0';
    wait for 1 ns;
    assert s = '1' report "FAIL: signal s" severity failure;
    assert \s\ = '0' report "FAIL: signal \s\" severity failure;
    assert \S\ = '0' report "FAIL: signal \S\" severity failure;
    assert g = 3 report "FAIL: generic g" severity failure;
    assert \G\ = 5 report "FAIL: generic \G\" severity failure;
    assert child_o = 42 report "FAIL: generic \g\ beside port g" severity failure;
    assert block_seen = '1' report "FAIL: block signal \s\" severity failure;
    assert f = 1 report "FAIL: constant f" severity failure;
    assert \f\(2) = 12 report "FAIL: function \f\" severity failure;
    assert w = 42 report "FAIL: type \word\" severity failure;
    assert word = 4 report "FAIL: signal word" severity failure;
    assert sums(0) = 106 report "FAIL: generate parameter \k\ (0)" severity failure;
    assert sums(1) = 107 report "FAIL: generate parameter \k\ (1)" severity failure;
    assert ev.\F\ = 9 report "FAIL: record choice \F\" severity failure;
    report "s=" & bit'image(s) & bit'image(\S\) & bit'image(\s\)
      & " g=" & integer'image(g) & integer'image(\G\)
      & " child=" & integer'image(child_o) & " block=" & bit'image(block_seen)
      & " f=" & integer'image(f) & integer'image(\f\(2))
      & " word=" & integer'image(word) & " sums=" & integer'image(sums(0))
      & integer'image(sums(1)) & " ev=" & integer'image(ev.\F\);
    report "PASS";
    wait;
  end process;
end architecture;
