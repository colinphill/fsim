-- fsim: top=e2_audit_vital_12(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.4: VitalTruthTable (body 24049-24119) accepts a table held in a named constant, including
-- a constant of the constrained subtype VitalTruthTableType(0 to n, 0 to m): the TruthTable formal is an ordinary
-- constant parameter of type VitalTruthTableType. Rows: ('1','1','1') ('0','-','0') ('-','0','0') ('-','-','X').
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_12 is
end entity;

architecture t of e2_audit_vital_12 is
  constant T_AND : VitalTruthTableType(0 to 3, 0 to 2) := (
    ('1', '1', '1'), ('0', '-', '0'), ('-', '0', '0'), ('-', '-', 'X'));
begin
  process
    variable ok : boolean := true;
    variable d : std_logic_vector(0 to 1);
    variable r : std_logic;
  begin
    d := "11"; r := VitalTruthTable(T_AND, d);
    assert r = '1' report "vital-ttconst: 11 got " & std_ulogic'image(r) & " expected '1' (row 0)" severity error;
    ok := ok and r = '1';
    d := "01"; r := VitalTruthTable(T_AND, d);
    assert r = '0' report "vital-ttconst: 01 got " & std_ulogic'image(r) & " expected '0' (row 1)" severity error;
    ok := ok and r = '0';
    d := "X1"; r := VitalTruthTable(T_AND, d);
    assert r = 'X' report "vital-ttconst: X1 got " & std_ulogic'image(r) & " expected 'X' (row 3, '-' maps to X)" severity error;
    ok := ok and r = 'X';
    assert ok report "vital-ttconst: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
