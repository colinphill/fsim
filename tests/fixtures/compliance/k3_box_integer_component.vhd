-- fsim: top=k3_box_integer_component std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.6.2, 7.3.3: a component and the entity it is bound to
-- both declare the formal generic function F with the box default
-- (`is <>`), its formal and result of the STD.STANDARD type INTEGER (16.3).
-- The component's F and the entity's F have conforming profiles, so the
-- default binding (7.3.3) associates the entity's F with the component's F;
-- the configured instance (7.3.2.2) does the same through its binding
-- indication's default generic map aspect. The component's F is the box
-- default decided at the instance: the F directly visible there, x + 5, so
-- each F(2) is 7. An instance of the entity itself (11.7.1) decides its own F
-- the same way.
entity k3_box_integer_child is
  generic (function f (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture a of k3_box_integer_child is
begin
  o <= f(2);
end architecture;

entity k3_box_integer_component is
end entity;

architecture t of k3_box_integer_component is
  function f (x : integer) return integer is
  begin
    return x + 5;
  end function;
  component k3_box_integer_child is
    generic (function f (x : integer) return integer is <>);
    port (o : out integer);
  end component;
  signal s_direct, s_default, s_cfg : integer;
  for by_cfg : k3_box_integer_child use entity work.k3_box_integer_child(a);
begin
  direct : entity work.k3_box_integer_child(a) port map (o => s_direct);
  by_default : k3_box_integer_child port map (o => s_default);
  by_cfg : k3_box_integer_child port map (o => s_cfg);

  process
  begin
    wait for 1 ns;
    assert s_direct = 7 report "direct: " & integer'image(s_direct) severity failure;
    assert s_default = 7 report "by_default: " & integer'image(s_default) severity failure;
    assert s_cfg = 7 report "by_cfg: " & integer'image(s_cfg) severity failure;
    if s_direct = 7 and s_default = 7 and s_cfg = 7 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
