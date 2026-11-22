-- fsim: top=e2_audit_vital_21(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.1/13.2: VitalCalcDelay declares NewVal and OldVal with default 'X' (all three overloads).
-- Body 9430 / 9481: with both X the delay is MAXIMUM(tr10, tr01) for VitalDelayType01 and VitalDelayType01Z, and the
-- scalar overload returns Delay (9406).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity e2_audit_vital_21 is
end entity;

architecture t of e2_audit_vital_21 is
begin
  process
    variable ok : boolean := true;
    variable r : time;
  begin
    r := VitalCalcDelay(Delay => VitalDelayType01'(3 ns, 5 ns));
    assert r = 5 ns report "vital-calcdefault: 01 got " & time'image(r) & " expected 5 ns" severity error;
    ok := ok and r = 5 ns;
    r := VitalCalcDelay(Delay => VitalDelayType01Z'(3 ns, 5 ns, 7 ns, 11 ns, 13 ns, 17 ns));
    assert r = 5 ns report "vital-calcdefault: 01Z got " & time'image(r) & " expected 5 ns" severity error;
    ok := ok and r = 5 ns;
    r := VitalCalcDelay(Delay => 9 ns);
    assert r = 9 ns report "vital-calcdefault: scalar got " & time'image(r) & " expected 9 ns" severity error;
    ok := ok and r = 9 ns;
    assert ok report "vital-calcdefault: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
