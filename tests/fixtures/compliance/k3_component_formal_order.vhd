-- fsim: top=k3_component_formal_order std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 7.3.3, 6.5.7: the default binding associates each local
-- generic and local port with the entity's formal of the same simple name,
-- whatever their order: the component lists its generics and ports in
-- another order than the entity, and positional maps of the instantiation
-- follow the component's order.
entity k3_cfo_leaf is
  generic (OFFSET : integer := 0; SCALE : integer := 1);
  port (a : in integer; b : in integer; y : out integer);
end entity;

architecture rtl of k3_cfo_leaf is
begin
  y <= (a - b) * SCALE + OFFSET;
end architecture;

entity k3_component_formal_order is
end entity;

architecture sim of k3_component_formal_order is
  component k3_cfo_leaf is
    generic (SCALE : integer := 1; OFFSET : integer := 0);
    port (y : out integer; b : in integer; a : in integer);
  end component;
  signal result : integer;
  signal minuend : integer := 7;
  signal subtrahend : integer := 2;
begin
  u : component k3_cfo_leaf
    generic map (3, 100)
    port map (result, subtrahend, minuend);

  check : process
  begin
    wait for 1 ns;
    assert result = 115
      report "FAIL: formals paired by position, not by name: "
        & integer'image(result)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
