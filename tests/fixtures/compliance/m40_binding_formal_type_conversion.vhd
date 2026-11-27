-- fsim: top=m40_binding_formal_type_conversion(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A type conversion in the formal part of a binding indication's port map
-- (IEEE 1076-2008 6.5.7.1, 7.3.2.1): `level(i) => q` converts the entity's
-- output port i to the integer type of the component's local port q, and
-- `bit(s) => d` is a closely related conversion of a port of the same
-- type (9.3.6); the actual part's conversion `r => bit(c)` converts the
-- local port the entity port reads. The ports drive the actuals through
-- the conversions (14.5.4).
package m40_bfc_pkg is
  type level is range -100 to 100;
end package;

entity m40_bfc_ent is
  port (r : in bit; s : out bit; i : out integer := 0);
end entity;

architecture e of m40_bfc_ent is
begin
  s <= not r;
  i <= 7 when r = '1' else -3;
end architecture;

entity m40_binding_formal_type_conversion is
end entity;

use work.m40_bfc_pkg.all;
architecture t of m40_binding_formal_type_conversion is
  component cmp is
    port (c : in bit; d : out bit; q : out level);
  end component;
  for u : cmp use entity work.m40_bfc_ent
    port map (r => bit(c), bit(s) => d, level(i) => q);
  signal sc, sd : bit;
  signal sq : level;
begin
  u : cmp port map (c => sc, d => sd, q => sq);
  process
    variable ok : boolean := true;
  begin
    sc <= '1';
    wait for 1 ns;
    if sd /= '0' or sq /= 7 then
      report "c=1: d=" & bit'image(sd) & " q=" & level'image(sq) severity warning;
      ok := false;
    end if;
    sc <= '0';
    wait for 1 ns;
    if sd /= '1' or sq /= -3 then
      report "c=0: d=" & bit'image(sd) & " q=" & level'image(sq) severity warning;
      ok := false;
    end if;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
