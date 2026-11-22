-- fsim: top=e2_audit_vital_17(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.2 (VITAL_Timing package body): concurrent VitalWireDelay (VitalDelayType, VitalDelayType01,
-- VitalDelayType01Z; body 10076-10119: OutSig <= TRANSPORT InSig AFTER Delay with Delay = VitalCalcDelay(InSig,
-- InSig'LAST_VALUE, twire)) and VitalSignalDelay (10120-10125: OutSig <= TRANSPORT InSig AFTER dly). Transport delay: a
-- 2 ns pulse passes through a 5 ns delay unchanged and, with rise 3 / fall 7, is widened to 6 ns.
-- a: '0', '1' at 10, '0' at 30, '1' at 50, '0' at 52. At time 0 the concurrent call runs once: LAST_VALUE = '0'.
--  w1 (5 ns): 'U' until 5, 0, 1 at 15, 0 at 35, 1 at 55, 0 at 57.
--  w2 (3 ns rise / 7 ns fall): 0 at 7, 1 at 13, 0 at 37, 1 at 53, 0 at 59.
--  w3 (VitalSignalDelay 4 ns): 0 at 4, 1 at 14, 0 at 34, 1 at 54, 0 at 56.
--  w4 (01Z delays tr01 1, tr10 2, tr0z 3, trz1 4, tr1z 5, trz0 6 ns) on t: 0 1 Z 0 Z 1 at 0 10 20 30 40 50:
--   0 at 2 (0->0 is tr10, 9446), 1 at 11, Z at 25 (1->Z tr1z), 0 at 36 (Z->0 trz0), Z at 43 (0->Z tr0z), 1 at 54 (Z->1 trz1).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity e2_audit_vital_17 is
end entity;

architecture t of e2_audit_vital_17 is
  signal a : std_ulogic := '0';
  signal tz : std_ulogic := '0';
  signal o1, o2, o3, o4 : std_ulogic := 'U';
begin
  a <= '1' after 10 ns, '0' after 30 ns, '1' after 50 ns, '0' after 52 ns;
  tz <= '1' after 10 ns, 'Z' after 20 ns, '0' after 30 ns, 'Z' after 40 ns, '1' after 50 ns;
  VitalWireDelay(o1, a, 5 ns);
  VitalWireDelay(o2, a, VitalDelayType01'(3 ns, 7 ns));  -- qualified: an aggregate alone fits 01 and 01Z (9.3.3.1)
  VitalSignalDelay(o3, a, 4 ns);
  VitalWireDelay(o4, tz, VitalDelayType01Z'(1 ns, 2 ns, 3 ns, 4 ns, 5 ns, 6 ns));
  check : process
    variable ok : boolean := true;
    procedure ck(got : std_ulogic; exp : character; tg : string) is
    begin
      if std_ulogic'image(got)(2) /= exp then
        ok := false;
        assert false report "vital-wire: " & tg & " got " & std_ulogic'image(got) & " expected " & exp severity error;
      end if;
    end procedure;
  begin
    wait for 1000 ps; ck(o1, 'U', "o1 t=1ns"); ck(o2, 'U', "o2 t=1ns"); ck(o3, 'U', "o3 t=1ns"); ck(o4, 'U', "o4 t=1ns");
    wait for 2000 ps; ck(o1, 'U', "o1 t=3ns"); ck(o2, 'U', "o2 t=3ns"); ck(o3, 'U', "o3 t=3ns"); ck(o4, '0', "o4 t=3ns");
    wait for 1500 ps; ck(o1, 'U', "o1 t=4.5ns"); ck(o2, 'U', "o2 t=4.5ns"); ck(o3, '0', "o3 t=4.5ns"); ck(o4, '0', "o4 t=4.5ns");
    wait for 1500 ps; ck(o1, '0', "o1 t=6ns"); ck(o2, 'U', "o2 t=6ns"); ck(o3, '0', "o3 t=6ns"); ck(o4, '0', "o4 t=6ns");
    wait for 2000 ps; ck(o1, '0', "o1 t=8ns"); ck(o2, '0', "o2 t=8ns"); ck(o3, '0', "o3 t=8ns"); ck(o4, '0', "o4 t=8ns");
    wait for 4000 ps; ck(o1, '0', "o1 t=12ns"); ck(o2, '0', "o2 t=12ns"); ck(o3, '0', "o3 t=12ns"); ck(o4, '1', "o4 t=12ns");
    wait for 2500 ps; ck(o1, '0', "o1 t=14.5ns"); ck(o2, '1', "o2 t=14.5ns"); ck(o3, '1', "o3 t=14.5ns"); ck(o4, '1', "o4 t=14.5ns");
    wait for 5500 ps; ck(o1, '1', "o1 t=20ns"); ck(o2, '1', "o2 t=20ns"); ck(o3, '1', "o3 t=20ns"); ck(o4, '1', "o4 t=20ns");
    wait for 10000 ps; ck(o1, '1', "o1 t=30ns"); ck(o2, '1', "o2 t=30ns"); ck(o3, '1', "o3 t=30ns"); ck(o4, 'Z', "o4 t=30ns");
    wait for 6500 ps; ck(o1, '0', "o1 t=36.5ns"); ck(o2, '1', "o2 t=36.5ns"); ck(o3, '0', "o3 t=36.5ns"); ck(o4, '0', "o4 t=36.5ns");
    wait for 1500 ps; ck(o1, '0', "o1 t=38ns"); ck(o2, '0', "o2 t=38ns"); ck(o3, '0', "o3 t=38ns"); ck(o4, '0', "o4 t=38ns");
    wait for 6000 ps; ck(o1, '0', "o1 t=44ns"); ck(o2, '0', "o2 t=44ns"); ck(o3, '0', "o3 t=44ns"); ck(o4, 'Z', "o4 t=44ns");
    wait for 10500 ps; ck(o1, '0', "o1 t=54.5ns"); ck(o2, '1', "o2 t=54.5ns"); ck(o3, '1', "o3 t=54.5ns"); ck(o4, '1', "o4 t=54.5ns");
    wait for 2000 ps; ck(o1, '1', "o1 t=56.5ns"); ck(o2, '1', "o2 t=56.5ns"); ck(o3, '0', "o3 t=56.5ns"); ck(o4, '1', "o4 t=56.5ns");
    wait for 1500 ps; ck(o1, '0', "o1 t=58ns"); ck(o2, '1', "o2 t=58ns"); ck(o3, '0', "o3 t=58ns"); ck(o4, '1', "o4 t=58ns");
    wait for 2000 ps; ck(o1, '0', "o1 t=60ns"); ck(o2, '0', "o2 t=60ns"); ck(o3, '0', "o3 t=60ns"); ck(o4, '1', "o4 t=60ns");
    assert ok report "vital-wire: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
