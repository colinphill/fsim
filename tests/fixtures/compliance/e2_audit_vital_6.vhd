-- fsim: top=e2_audit_vital_6(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.4: VitalIDENT with an explicit ResultMap (body 20563-20569:
-- RETURN ResultMap(To_UX01Z(Data)); To_UX01Z is the cvt_to_ux01z table 18373-18374, 'U','X','0','1','Z','X','0','1','X'
-- for U X 0 1 Z W L H -). VitalResultZMapType is array (UX01Z) of std_ulogic, five elements.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_6 is
end entity;

architecture t of e2_audit_vital_6 is
begin
  process
    variable ok : boolean := true;
    constant MAPZ : VitalResultZMapType := ('U', 'X', 'L', 'H', 'W');
    constant IM : string := "UX01ZWLH-";
    constant EXP : string := "UXLHWXLHX";   -- body 18374 then MAPZ: U->U, X->X, 0->L, 1->H, Z->W, W->X, L->L, H->H, -->X
    variable r : std_ulogic;
  begin
    for a in std_ulogic loop
      r := VitalIDENT(a, MAPZ);
      if std_ulogic'image(r)(2) /= EXP(std_ulogic'pos(a) + 1) then
        ok := false;
        assert false report "vital-ident: map(" & IM(std_ulogic'pos(a) + 1 to std_ulogic'pos(a) + 1) & ") got "
          & std_ulogic'image(r) & " expected " & EXP(std_ulogic'pos(a) + 1 to std_ulogic'pos(a) + 1) severity error;
      end if;
    end loop;
    assert ok report "vital-ident: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
