-- fsim: top=e2_audit_vital_11(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.2 (VITAL_Timing package body): VitalCalcDelay (all three Delay overloads, body 9400-9485)
-- and VitalExtendToFillDelay (9371-9397). Delay values are distinct so every branch is identifiable:
-- VitalDelayType01 (tr01, tr10) = (3 ns, 5 ns); VitalDelayType01Z (tr01, tr10, tr0z, trz1, tr1z, trz0) =
-- (3, 5, 7, 11, 13, 17) ns. The expected delays below are the 9x9 (OldVal, NewVal) tables obtained by case analysis of
-- the body: OldVal rows U X 0 1 Z W L H - against NewVal columns in the same order (entries are delays in ns).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity e2_audit_vital_11 is
end entity;

architecture t of e2_audit_vital_11 is
begin
  process
    variable ok : boolean := true;
    variable nf : integer := 0;
    constant IM : string := "UX01ZWLH-";
    type tbl_t is array (0 to 80) of integer;
    function img(x : std_ulogic) return string is
    begin
      return IM(std_ulogic'pos(x) + 1 to std_ulogic'pos(x) + 1);
    end function;
    procedure cki(got, exp : integer; tag : string) is
    begin
      if got /= exp then
        ok := false; nf := nf + 1;
        if nf <= 25 then
          assert false report "vital-delay: " & tag & " got " & integer'image(got) & " expected " & integer'image(exp) severity error;
        end if;
      end if;
    end procedure;
    constant D01 : VitalDelayType01 := (3 ns, 5 ns);
    constant D01Z : VitalDelayType01Z := (3 ns, 5 ns, 7 ns, 11 ns, 13 ns, 17 ns);
    -- VitalCalcDelay(VitalDelayType01), 81 entries indexed old*9 + new (body 9409-9434)
    constant E01 : tbl_t := (
      5, 5, 5, 3, 5, 5, 5, 3, 5,
      5, 5, 5, 3, 5, 5, 5, 3, 5,
      3, 3, 5, 3, 3, 3, 5, 3, 3,
      5, 5, 5, 3, 5, 5, 5, 3, 5,
      3, 3, 5, 3, 5, 3, 5, 3, 3,
      5, 5, 5, 3, 5, 5, 5, 3, 5,
      3, 3, 5, 3, 3, 3, 5, 3, 3,
      5, 5, 5, 3, 5, 5, 5, 3, 5,
      5, 5, 5, 3, 5, 5, 5, 3, 5);
    -- VitalCalcDelay(VitalDelayType01Z), 81 entries indexed old*9 + new (body 9436-9485)
    constant E01Z : tbl_t := (
      5, 5, 17, 11, 13, 5, 17, 11, 5,
      5, 5, 17, 11, 13, 5, 17, 11, 5,
      3, 3, 5, 3, 7, 3, 5, 3, 3,
      5, 5, 5, 3, 13, 5, 5, 3, 5,
      11, 11, 17, 11, 13, 11, 17, 11, 11,
      5, 5, 17, 11, 13, 5, 17, 11, 5,
      3, 3, 5, 3, 7, 3, 5, 3, 3,
      5, 5, 5, 3, 13, 5, 5, 3, 5,
      5, 5, 17, 11, 13, 5, 17, 11, 5);
    variable r : time;
    variable x01 : VitalDelayType01;
    variable xz : VitalDelayType01Z;
    variable xg : VitalDelayType01Z;
  begin
    for o in std_ulogic loop for n in std_ulogic loop
      r := VitalCalcDelay(n, o, D01);
      cki(r / 1 ns, E01(std_ulogic'pos(o) * 9 + std_ulogic'pos(n)), "CalcDelay01 old=" & img(o) & " new=" & img(n));
      r := VitalCalcDelay(NewVal => n, OldVal => o, Delay => D01Z);
      cki(r / 1 ns, E01Z(std_ulogic'pos(o) * 9 + std_ulogic'pos(n)), "CalcDelay01Z old=" & img(o) & " new=" & img(n));
      r := VitalCalcDelay(n, o, 4 ns);
      cki(r / 1 ns, 4, "CalcDelay scalar old=" & img(o) & " new=" & img(n) & " (body 9406: RETURN delay)");
    end loop; end loop;
    -- literal spot checks
    r := VitalCalcDelay('1', '0', D01); cki(r / 1 ns, 3, "01: 0->1 = tr01 (9418)");
    r := VitalCalcDelay('0', '1', D01); cki(r / 1 ns, 5, "01: 1->0 = tr10 (9417)");
    r := VitalCalcDelay('Z', '0', D01); cki(r / 1 ns, 3, "01: 0->Z = tr01 (9421)");
    r := VitalCalcDelay('Z', '1', D01); cki(r / 1 ns, 5, "01: 1->Z = tr10 (9422)");
    r := VitalCalcDelay('Z', 'X', D01); cki(r / 1 ns, 5, "01: X->Z = MAXIMUM (9423)");
    r := VitalCalcDelay('X', 'Z', D01); cki(r / 1 ns, 3, "01: Z->X = MINIMUM(tr10,tr01) = 3 (9429)");
    r := VitalCalcDelay('X', '0', D01); cki(r / 1 ns, 3, "01: 0->X = tr01 (9427)");
    r := VitalCalcDelay('W', '1', D01); cki(r / 1 ns, 5, "01: 1->W = tr10 (9428)");
    r := VitalCalcDelay('0', '0', D01Z); cki(r / 1 ns, 5, "01Z: 0->0 = tr10 (9446)");
    r := VitalCalcDelay('1', '1', D01Z); cki(r / 1 ns, 3, "01Z: 1->1 = tr01 (9465)");
    r := VitalCalcDelay('Z', '0', D01Z); cki(r / 1 ns, 7, "01Z: 0->Z = tr0z (9459)");
    r := VitalCalcDelay('Z', '1', D01Z); cki(r / 1 ns, 13, "01Z: 1->Z = tr1z (9466)");
    r := VitalCalcDelay('0', 'Z', D01Z); cki(r / 1 ns, 17, "01Z: Z->0 = trz0 (9471)");
    r := VitalCalcDelay('1', 'Z', D01Z); cki(r / 1 ns, 11, "01Z: Z->1 = trz1 (9472)");
    r := VitalCalcDelay('Z', 'Z', D01Z); cki(r / 1 ns, 13, "01Z: Z->Z = MAXIMUM(tr0z,tr1z) (9473)");
    r := VitalCalcDelay('X', 'Z', D01Z); cki(r / 1 ns, 11, "01Z: Z->X = MINIMUM(trz1,trz0) (9474)");
    r := VitalCalcDelay('X', '0', D01Z); cki(r / 1 ns, 3, "01Z: 0->X = MINIMUM(tr01,tr0z) (9460)");
    r := VitalCalcDelay('X', '1', D01Z); cki(r / 1 ns, 5, "01Z: 1->X = MINIMUM(tr10,tr1z) (9467)");
    r := VitalCalcDelay('0', 'X', D01Z); cki(r / 1 ns, 17, "01Z: X->0 = MAXIMUM(tr10,trz0) (9478)");
    r := VitalCalcDelay('1', 'U', D01Z); cki(r / 1 ns, 11, "01Z: U->1 = MAXIMUM(tr01,trz1) (9479)");
    r := VitalCalcDelay('Z', '-', D01Z); cki(r / 1 ns, 13, "01Z: -->Z = MAXIMUM(tr1z,tr0z) (9480)");
    r := VitalCalcDelay('X', 'W', D01Z); cki(r / 1 ns, 5, "01Z: W->X = MAXIMUM(tr10,tr01) (9481)");
    r := VitalCalcDelay('H', 'L', D01Z); cki(r / 1 ns, 3, "01Z: L->H = tr01 (L is treated as 0, H as 1)");
    -- VitalExtendToFillDelay (9371-9397)
    xz := VitalExtendToFillDelay(4 ns);
    cki(xz(tr01) / 1 ns, 4, "Extend scalar tr01"); cki(xz(tr10) / 1 ns, 4, "Extend scalar tr10");
    cki(xz(tr0z) / 1 ns, 4, "Extend scalar tr0z"); cki(xz(trz1) / 1 ns, 4, "Extend scalar trz1");
    cki(xz(tr1z) / 1 ns, 4, "Extend scalar tr1z"); cki(xz(trz0) / 1 ns, 4, "Extend scalar trz0");
    xz := VitalExtendToFillDelay(D01);
    cki(xz(tr01) / 1 ns, 3, "Extend01 tr01"); cki(xz(tr10) / 1 ns, 5, "Extend01 tr10");
    cki(xz(tr0z) / 1 ns, 3, "Extend01 tr0z = tr01 (9384)"); cki(xz(trz1) / 1 ns, 3, "Extend01 trz1 = tr01 (9385)");
    cki(xz(tr1z) / 1 ns, 5, "Extend01 tr1z = tr10 (9387)"); cki(xz(trz0) / 1 ns, 5, "Extend01 trz0 = tr10 (9388)");
    xz := VitalExtendToFillDelay(D01Z);
    cki(xz(tr01) / 1 ns, 3, "Extend01Z tr01"); cki(xz(tr10) / 1 ns, 5, "Extend01Z tr10");
    cki(xz(tr0z) / 1 ns, 7, "Extend01Z tr0z"); cki(xz(trz1) / 1 ns, 11, "Extend01Z trz1");
    cki(xz(tr1z) / 1 ns, 13, "Extend01Z tr1z"); cki(xz(trz0) / 1 ns, 17, "Extend01Z trz0");
    x01 := (7 ns, 9 ns); xz := VitalExtendToFillDelay(x01);
    cki(xz(tr01) / 1 ns, 7, "Extend01 variable tr01"); cki(xz(trz1) / 1 ns, 7, "Extend01 variable trz1");
    cki(xz(trz0) / 1 ns, 9, "Extend01 variable trz0");
    xg := (1 ns, 2 ns, 3 ns, 4 ns, 5 ns, 6 ns); xz := VitalExtendToFillDelay(xg);
    cki(xz(trz0) / 1 ns, 6, "Extend01Z variable identity (9396)");
    assert ok report "vital-delay: FAIL (" & integer'image(nf) & " mismatches)" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
