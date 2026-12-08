-- SPDX-License-Identifier: Apache-2.0
-- REPLAN R5 S5: an architecture function whose body names nothing of its
-- entity or architecture is one program for every instance (key part 43);
-- one naming a generic of the entity stays in line (IEEE 1076-2008 12.1).
entity arch_leaf is
  generic (K : natural);
  port (a : in natural; r : out natural; g : out natural);
end entity;

architecture rtl of arch_leaf is
  function twice_plus(x : natural; y : natural) return natural is
    variable t : natural;
  begin
    t := x * 2;
    return t + y;
  end function;

  function plus_k(x : natural) return natural is
  begin
    return x + K;
  end function;
begin
  process (a)
  begin
    r <= twice_plus(a, 1);
    g <= plus_k(a);
  end process;
end architecture;

entity top is
end entity;

architecture rtl of top is
  signal a : natural := 5;
  signal r1, r2, r3, g1, g2, g3 : natural;
begin
  i1 : entity work.arch_leaf generic map (K => 1) port map (a, r1, g1);
  i2 : entity work.arch_leaf generic map (K => 2) port map (a, r2, g2);
  i3 : entity work.arch_leaf generic map (K => 1) port map (a, r3, g3);

  process
  begin
    wait for 1 ns;
    report "ctx r=" & integer'image(r1 + r2 + r3);
    report "ctx g=" & integer'image(g1 * 100 + g2 * 10 + g3);
    wait;
  end process;
end architecture;
