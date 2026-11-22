-- fsim: top=e2_audit_vital_19(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.4 (VITAL_Primitives package body): VitalResolve (24397-24407: q <= resolved(Data) on the
-- std_ulogic_vector copy of Data).
-- VitalResolve over Data = (d0, d1): resolution table of std_logic_1164 (resolved): (0,Z)->0, (1,Z)->1, (Z,Z)->Z, (0,1)->X,
--   (L,H)->W, (H,Z)->H, (U,1)->U, (-,1)->X.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_19 is
end entity;

architecture t of e2_audit_vital_19 is
  signal data : std_logic_vector(0 to 1) := "ZZ";
  signal r : std_ulogic := 'U';
begin
  VitalResolve(q => r, Data => data);
  data <= "0Z" after 100 ns, "1Z" after 110 ns, "ZZ" after 120 ns, "01" after 130 ns, "LH" after 140 ns,
          "HZ" after 150 ns, "U1" after 160 ns, "-1" after 170 ns;
  check : process
    variable ok : boolean := true;
    procedure ck(got : std_ulogic; exp : character; tg : string) is
    begin
      if std_ulogic'image(got)(2) /= exp then
        ok := false;
        assert false report "vital-conc: " & tg & " got " & std_ulogic'image(got) & " expected " & exp severity error;
      end if;
    end procedure;
  begin
    wait for 101500 ps; ck(r, '0', "resolve (0,Z) t=101.5");
    wait for 10 ns; ck(r, '1', "resolve (1,Z)");
    wait for 10 ns; ck(r, 'Z', "resolve (Z,Z)");
    wait for 10 ns; ck(r, 'X', "resolve (0,1)");
    wait for 10 ns; ck(r, 'W', "resolve (L,H)");
    wait for 10 ns; ck(r, 'H', "resolve (H,Z)");
    wait for 10 ns; ck(r, 'U', "resolve (U,1)");
    wait for 10 ns; ck(r, 'X', "resolve (-,1)");
    assert ok report "vital-conc: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
