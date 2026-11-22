-- fsim: top=e2_audit_vital_20(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.4: the std_logic overload of VitalTruthTable (body 24121-24143) on a table with two output
-- columns: OutSize = 2, the body calls the vector overload, reports ErrTabResLrg (severity WARNING, 18498) and returns
-- TempResult(0), the rightmost output column. Rows ('0','0','0','1') ('1','-','Z','-') ('-','-','X','0').
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_20 is
end entity;

architecture t of e2_audit_vital_20 is
begin
  process
    variable ok : boolean := true;
    variable d : std_logic_vector(0 to 1);
    variable r : std_logic;
  begin
    d := "00"; r := VitalTruthTable((('0', '0', '0', '1'), ('1', '-', 'Z', '-'), ('-', '-', 'X', '0')), d);
    assert r = '1' report "vital-ttwide: 00 got " & std_ulogic'image(r) & " expected '1' (last column of row 0)" severity error;
    ok := ok and r = '1';
    d := "10"; r := VitalTruthTable((('0', '0', '0', '1'), ('1', '-', 'Z', '-'), ('-', '-', 'X', '0')), d);
    assert r = 'X' report "vital-ttwide: 10 got " & std_ulogic'image(r) & " expected 'X' (row 1 last column '-' -> X)" severity error;
    ok := ok and r = 'X';
    d := "01"; r := VitalTruthTable((('0', '0', '0', '1'), ('1', '-', 'Z', '-'), ('-', '-', 'X', '0')), d);
    assert r = '0' report "vital-ttwide: 01 got " & std_ulogic'image(r) & " expected '0' (row 2 last column)" severity error;
    ok := ok and r = '0';
    assert ok report "vital-ttwide: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
