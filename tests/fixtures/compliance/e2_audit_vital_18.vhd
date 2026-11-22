-- fsim: top=e2_audit_vital_18(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.4 (VITAL_Primitives package body): concurrent VitalAND2 / VitalINV / VitalBUFIF1 with equal rise
-- and fall delays (body 21386-21458, 23077-23126, 22867-22940). Inputs change far apart (no glitch handling involved), so the output is the function value
-- (UX01 through the default ResultMap, body 20346 ResultMap(a AND b)) 1 ns (delay) after each input event; the initial
-- evaluation at time 0 also appears after the delay (the concurrent procedure runs once at time 0).
-- a: 0, 1 at 10, 1 at 40 (b rises), X at 70. b: 1 until 40: 0 ... see the table: q = a AND b.
--   a: 0 @0, 1 @10, 1 @10 ; b: 1 @0, 0 @30, 1 @50 ; a: X @70, 0 @90
--   q (AND2 1 ns): U until 1, 0 @1 (0 and 1), 1 @11 (1 and 1), 0 @31 (1 and 0), 0 stays, 1 @51 (1 and 1), X @71 (X and 1), 0 @91.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_18 is
end entity;

architecture t of e2_audit_vital_18 is
  signal a, b : std_ulogic := '0';
  signal q, qi : std_ulogic := 'U';
begin
  b <= '1' after 0 ns, '0' after 30 ns, '1' after 50 ns;
  a <= '1' after 10 ns, 'X' after 70 ns, '0' after 90 ns;
  VitalAND2(q => q, a => a, b => b, tpd_a_q => (1 ns, 1 ns), tpd_b_q => (1 ns, 1 ns));
  VitalINV(q => qi, a => a, tpd_a_q => (2 ns, 2 ns));  -- formals a/tpd_a_q (1076.4-2000 VITAL_Primitives VitalINV)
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
    wait for 500 ps; ck(q, 'U', "q t=0.5");
    wait for 1 ns; ck(q, '0', "q t=1.5 (0 and 1)");
    wait for 10 ns; ck(q, '1', "q t=11.5 (1 and 1)");
    wait for 20 ns; ck(q, '0', "q t=31.5 (1 and 0)");
    wait for 20 ns; ck(q, '1', "q t=51.5 (1 and 1) after b rises");
    wait for 20 ns; ck(q, 'X', "q t=71.5 (X and 1)");
    wait for 20 ns; ck(q, '0', "q t=91.5 (0 and 1)");
    assert ok report "vital-conc: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
