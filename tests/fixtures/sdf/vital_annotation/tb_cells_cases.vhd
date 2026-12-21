-- SPDX-License-Identifier: Apache-2.0
--
-- A globally static aggregate as a generic actual: tpd_a_y => (r(i), f(i)) in
-- a FOR generate, where r and f are constant arrays of TIME and i is the
-- generate parameter (IEEE 1076-2019 14.4.2.1, 11.8). The actual has the
-- value of its own generate iteration, and the cell receives it.
-- r = (2 ns, 3 ns) and f = (4 ns, 5 ns). The default tipd_a = (0.5, 0.7) ns:
-- a_ipd falls at 0.7 ns, rises at 10.5 ns and falls at 30.7 ns, and each
-- output follows by its tpd_a_y:
--   y0 falls at 0.7 + 4 = 4.7 ns, rises at 10.5 + 2 = 12.5 ns, falls at
--   30.7 + 4 = 34.7 ns;
--   y1 falls at 0.7 + 5 = 5.7 ns, rises at 10.5 + 3 = 13.5 ns, falls at
--   30.7 + 5 = 35.7 ns.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity tb_aggregate is end entity;

architecture t of tb_aggregate is
  type delay_array is array (0 to 1) of time;
  constant r : delay_array := (2 ns, 3 ns);
  constant f : delay_array := (4 ns, 5 ns);
  component vbuf
    generic (tpd_a_y : VitalDelayType01);
    port (a : in std_logic; y : out std_logic);
  end component;
  signal a : std_logic := '0';
  signal y : std_logic_vector(0 to 1);
begin
  g : for i in 0 to 1 generate
    u : vbuf generic map (tpd_a_y => (r(i), f(i))) port map (a, y(i));
  end generate;

  stim : process
  begin
    wait for 10 ns;
    a <= '1';
    wait for 20 ns;
    a <= '0';
    wait;
  end process;

  m : for i in 0 to 1 generate
    mon : process (y(i))
    begin
      if y(i)'event then
        report "TRACE y" & integer'image(i) & "=" & std_logic'image(y(i))
          & " @" & time'image(now);
      end if;
    end process;
  end generate;
end architecture;

--
-- The delay element p1 with device_30.sdf: DEVICE z (6 ns) sets tdevice_p1_z
-- (IEEE 1076.4-2000 5.2.7.1.6). a is 0 at 0 ns, 1 at 10 ns and 0 at 30 ns, so
-- z is 0 at 6 ns, 1 at 16 ns and 0 at 36 ns.
library ieee;
use ieee.std_logic_1164.all;

entity tb_device is end entity;

architecture t of tb_device is
  component vdev port (a : in std_logic; z : out std_logic); end component;
  signal a : std_logic;
  signal z : std_logic;
begin
  p1 : vdev port map (a, z);

  stim : process
  begin
    a <= '0';
    wait for 10 ns;
    a <= '1';
    wait for 20 ns;
    a <= '0';
    wait;
  end process;

  mon : process (z)
  begin
    if z'event then
      report "TRACE z=" & std_logic'image(z) & " @" & time'image(now);
    end if;
  end process;
end architecture;

--
-- Two buffers with the stimulus of tb_path (a rises at 10 ns, falls at 30 ns).
-- increment_30.sdf: u1 gets ABSOLUTE tipd_a = (1, 2) ns and tpd_a_y = (3, 4) ns,
-- then INCREMENT (0.5, 0.5) and (1, 2) ns, so the generics are
-- tipd_a = (1.5, 2.5) ns and tpd_a_y = (4, 6) ns (IEEE 1076.4-2000 5.2.7.1.1).
--   y1 falls at 2.5 + 6 = 8.5 ns, rises at 10 + 1.5 + 4 = 15.5 ns and falls
--   at 30 + 2.5 + 6 = 38.5 ns.
-- u2 only gets INCREMENT tpd_a_y (1, 2) ns on its default (1, 2) ns: (2, 4) ns,
-- with the default tipd_a = (0.5, 0.7) ns.
--   y2 falls at 0.7 + 4 = 4.7 ns, rises at 10 + 0.5 + 2 = 12.5 ns and falls
--   at 30 + 0.7 + 4 = 34.7 ns.
library ieee;
use ieee.std_logic_1164.all;

entity tb_increment is end entity;

architecture t of tb_increment is
  component vbuf port (a : in std_logic; y : out std_logic); end component;
  signal a : std_logic := '0';
  signal y1, y2 : std_logic;
begin
  u1 : vbuf port map (a, y1);
  u2 : vbuf port map (a, y2);

  stim : process
  begin
    wait for 10 ns;
    a <= '1';
    wait for 20 ns;
    a <= '0';
    wait;
  end process;

  mon1 : process (y1)
  begin
    if y1'event then
      report "TRACE y1=" & std_logic'image(y1) & " @" & time'image(now);
    end if;
  end process;

  mon2 : process (y2)
  begin
    if y2'event then
      report "TRACE y2=" & std_logic'image(y2) & " @" & time'image(now);
    end if;
  end process;
end architecture;

--
-- Two buffers in series. interconnect_30.sdf: INTERCONNECT u1.y u2.a (2, 3) ns
-- sets tipd_a of u2 (IEEE 1076.4-2000 5.2.7.1.4); u1 keeps the defaults
-- tipd_a = (0.5, 0.7) ns and tpd_a_y = (1, 2) ns, and so does tpd_a_y of u2.
--   u1: a_ipd falls at 0.7 ns, m falls at 0.7 + 2 = 2.7 ns; a rises at 10 ns,
--   m rises at 10.5 + 1 = 11.5 ns; a falls at 30 ns, m falls at 30.7 + 2 =
--   32.7 ns.
--   u2: its input follows m with its tipd_a: falling 3 ns, rising 2 ns, so
--   y falls at 2.7 + 3 + 2 = 7.7 ns, rises at 11.5 + 2 + 1 = 14.5 ns and falls
--   at 32.7 + 3 + 2 = 37.7 ns.
library ieee;
use ieee.std_logic_1164.all;

entity tb_interconnect is end entity;

architecture t of tb_interconnect is
  component vbuf port (a : in std_logic; y : out std_logic); end component;
  signal a : std_logic := '0';
  signal m, y : std_logic;
begin
  u1 : vbuf port map (a, m);
  u2 : vbuf port map (m, y);

  stim : process
  begin
    wait for 10 ns;
    a <= '1';
    wait for 20 ns;
    a <= '0';
    wait;
  end process;

  mon_m : process (m)
  begin
    if m'event then
      report "TRACE m=" & std_logic'image(m) & " @" & time'image(now);
    end if;
  end process;

  mon_y : process (y)
  begin
    if y'event then
      report "TRACE y=" & std_logic'image(y) & " @" & time'image(now);
    end if;
  end process;
end architecture;
