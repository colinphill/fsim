-- fsim: top=e2_audit_vital_27(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 13.4 VITAL_Primitives: the signal VitalTruthTable
-- procedures (body :24144-24190) compute the function VitalTruthTable
-- (TruthTable, DataIn) once per call and assign Result <= TempResult; the
-- std_logic Result takes TempResult(0), the rightmost output column, after
-- the warning ErrTabResLrg when the table has more than one output column.
-- Called from a process and as a concurrent procedure call (which waits on
-- DataIn, IEEE 1076-2008 11.4). Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_27 is
end entity;

architecture t of e2_audit_vital_27 is
  -- Inputs a, b; outputs a xor b, a and b.
  constant TT2 : VitalTruthTableType(0 to 3, 0 to 3) := (
    ('0', '0', '0', '0'), ('0', '1', '1', '0'),
    ('1', '0', '1', '0'), ('1', '1', '0', '1'));
  constant TT1 : VitalTruthTableType(0 to 3, 0 to 2) := (
    ('0', '0', '0'), ('0', '1', '1'), ('1', '0', '1'), ('1', '1', '0'));
  signal din : std_logic_vector(0 to 1) := "01";
  signal qv : std_logic_vector(0 to 1);
  signal qs, qw, qc : std_logic;
begin
  VitalTruthTable(qc, TT1, din);

  process
    variable ok : boolean := true;
  begin
    VitalTruthTable(qv, TT2, din);
    VitalTruthTable(qs, TT1, din);
    VitalTruthTable(qw, TT2, din);
    wait for 1 ns;
    if qv /= "10" or qs /= '1' or qw /= '0' or qc /= '1' then
      report "case 1: " & to_string(qv) & " " & std_logic'image(qs) & " "
        & std_logic'image(qw) & " " & std_logic'image(qc) severity error;
      ok := false;
    end if;
    din <= "11";
    wait for 1 ns;
    VitalTruthTable(qv, TT2, din);
    VitalTruthTable(qw, TT2, din);
    wait for 1 ns;
    if qv /= "01" or qw /= '1' or qc /= '0' then
      report "case 2: " & to_string(qv) & " " & std_logic'image(qw) & " "
        & std_logic'image(qc) severity error;
      ok := false;
    end if;
    din <= "1X";
    wait for 1 ns;
    VitalTruthTable(qv, TT2, din);
    wait for 1 ns;
    if qv /= "XX" or qc /= 'X' then
      report "case 3: " & to_string(qv) & " " & std_logic'image(qc)
        severity error;
      ok := false;
    end if;
    assert ok report "vital_27: FAIL" severity error;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
