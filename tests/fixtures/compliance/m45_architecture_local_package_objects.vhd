-- fsim: top=m45_architecture_local_package_objects(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.7, 14.4.2.1, 14.5.2: a package declared in an
-- architecture or block declarative part is elaborated with that region,
-- so its signals and shared variables are objects of each elaboration of
-- the region: each instance of the leaf has its own lp.ps and lp.sv, and
-- a block's local package its own. F-K-V156 (with F-K-V149). Vivado xsim
-- 2025.2.1 does not simulate a package declared in an architecture
-- ("not supported yet"), so the values follow the LRM text.
entity m45_architecture_local_package_objects_leaf is
  generic (seed : integer);
  port (o_ps : out bit; o_count : out integer);
end entity;

architecture a of m45_architecture_local_package_objects_leaf is
  package lp is
    constant k : integer := 7;
    signal ps : bit := '1';
    type counter is protected
      procedure inc (by : integer);
      impure function get return integer;
    end protected;
    shared variable sv : counter;
  end package;
  package body lp is
    type counter is protected body
      variable n : integer := 0;
      procedure inc (by : integer) is begin n := n + by; end procedure;
      impure function get return integer is begin return n; end function;
    end protected body;
  end package body;
begin
  process
  begin
    if seed = 1 then
      lp.ps <= '0';
    end if;
    lp.sv.inc(seed * lp.k);
    wait for 1 ns;
    o_ps <= lp.ps;
    o_count <= lp.sv.get;
    wait;
  end process;
end architecture;

entity m45_architecture_local_package_objects is
end entity;

architecture t of m45_architecture_local_package_objects is
  signal p1, p2, pb : bit;
  signal c1, c2 : integer;
begin
  u1 : entity work.m45_architecture_local_package_objects_leaf
    generic map (seed => 1) port map (o_ps => p1, o_count => c1);
  u2 : entity work.m45_architecture_local_package_objects_leaf
    generic map (seed => 2) port map (o_ps => p2, o_count => c2);
  b : block
    package bp is
      signal flag : bit := '0';
    end package;
  begin
    bp.flag <= '1' after 1 ns;
    pb <= bp.flag;
  end block;
  process
  begin
    wait for 2 ns;
    assert p1 = '0' and p2 = '1'
      report "FAIL: each instance has its own lp.ps" severity failure;
    assert c1 = 7 and c2 = 14
      report "FAIL: each instance has its own lp.sv" severity failure;
    assert pb = '1' report "FAIL: block-local package signal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
