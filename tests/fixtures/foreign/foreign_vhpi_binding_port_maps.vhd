-- SPDX-License-Identifier: Apache-2.0
-- Component instances bound to one entity: by the default binding (u1),
-- by configuration specifications whose port maps rename the locals (u2,
-- u4) or swap them (u3, u5), each with a named (u1..u3) or a positional
-- (u4, u5) instantiation map. The formal of each association element of
-- an instance is the entity port the binding indication associates with
-- the component local the element names: a written port map associates
-- the entity port with the local its actual names (IEEE 1076-2019
-- 7.3.2.1, 6.5.7.1), the default port map the entity port of the same
-- simple name (7.3.3). A positional element names the local at its
-- position in the component declaration (6.5.7.1).
entity bpm_ent is
  port (a : in bit; b : in bit; y : out bit);
end entity;

architecture e of bpm_ent is
begin
  y <= a and not b;
end architecture;

entity top is
end entity;

architecture t of top is
  component bpm_ent is
    port (a : in bit; b : in bit; y : out bit);
  end component;
  component ren is
    port (x : in bit; z : in bit; w : out bit);
  end component;
  component sw is
    port (a : in bit; b : in bit; y : out bit);
  end component;
  for u2, u4 : ren use entity work.bpm_ent port map (a => x, b => z, y => w);
  for u3, u5 : sw use entity work.bpm_ent port map (a => b, b => a, y => y);
  signal s1, s2, s3, s4, s5, o1, o2, o3, o4, o5 : bit;
begin
  u1 : bpm_ent port map (a => s1, b => '0', y => o1);
  u2 : ren port map (x => s2, z => '0', w => o2);
  u3 : sw port map (a => s3, b => '0', y => o3);
  u4 : ren port map (s4, '0', o4);
  u5 : sw port map (s5, '0', o5);
  drive : process
  begin
    s1 <= '1';
    s2 <= '1';
    s3 <= '1';
    s4 <= '1';
    s5 <= '1';
    wait;
  end process;
end architecture;
