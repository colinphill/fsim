-- SPDX-License-Identifier: Apache-2.0
-- An instance whose port map converts in the formal part: a conversion
-- function (`inv(s) => sd`) and a type conversion (`level(i) => sq`) of
-- output ports, beside a plain association (IEEE 1076-2019 6.5.7.1,
-- 14.5.4). In the VHPI model each association element has the conversion
-- as vhpiFormal (classes convFunc and typeConv) and the signal of the
-- actual part as vhpiActual (19.12.2.2); the design declares no other
-- signal and no other statement (19.4.3, 19.5).
package cv is
  type level is range -100 to 100;
  function inv (x : bit) return bit;
end package;

package body cv is
  function inv (x : bit) return bit is
  begin
    return not x;
  end function;
end package body;

entity ent is
  port (r : in bit; s : out bit; i : out integer := 0);
end entity;

architecture e of ent is
begin
  s <= r;
  i <= 7 when r = '1' else -3;
end architecture;

use work.cv.all;
entity top is
end entity;

architecture t of top is
  signal sc, sd : bit;
  signal sq : level;
begin
  u : entity work.ent port map (r => sc, inv(s) => sd, level(i) => sq);
  drive : process
  begin
    sc <= '0';
    wait for 10 ns;
    sc <= '1';
    wait;
  end process;
end architecture;
