-- fsim: top=e3_vital_truth_table_symbol(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 13.4 (VITAL_Primitives body, VitalTruthTable): a truth
-- table symbol that ValidTruthTableInput rejects in the input portion ('Z') is
-- a RUN-TIME error of the row the search reaches: VitalError(ErrInpSym) reports
-- ERROR "VitalTruthTable: Illegal symbol in the input portion of a Truth/State
-- table." with the symbol, the search ends and the result is 'X'. A row the
-- search never reaches (an earlier row matched, or an earlier column of the row
-- did not match) reports nothing. The run prints exactly the ERROR reports of
-- e3_vital_truth_table_symbol.expected-errors and then PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e3_vital_truth_table_symbol is
end entity;

architecture t of e3_vital_truth_table_symbol is
  -- 'Z' in the first input column of the first row: reached by every input
  constant TB1 : VitalTruthTableType(0 to 1, 0 to 1) := (('Z', '1'), ('0', '0'));
  -- row 0 matches input '0'; row 1 (input 'Z') is reached only by input '1'
  constant TB2 : VitalTruthTableType(0 to 1, 0 to 1) := (('0', '1'), ('Z', '0'));
  -- the second column is only looked at when the first matched
  constant TB3 : VitalTruthTableType(0 to 1, 0 to 2) := (('1', 'Z', '1'), ('0', '0', '0'));
begin
  process
    variable ok : boolean := true;
    variable r : std_logic;
  begin
    r := VitalTruthTable(TB1, "1");
    if r /= 'X' then ok := false; assert false report "e3-truth: TB1 '1' got " & std_ulogic'image(r) severity error; end if;
    r := VitalTruthTable(TB1, "0");
    if r /= 'X' then ok := false; assert false report "e3-truth: TB1 '0' got " & std_ulogic'image(r) severity error; end if;
    -- the matching row 0 ends the search: no report
    r := VitalTruthTable(TB2, "0");
    if r /= '1' then ok := false; assert false report "e3-truth: TB2 '0' got " & std_ulogic'image(r) severity error; end if;
    -- row 0 does not match; row 1 is reached
    r := VitalTruthTable(TB2, "1");
    if r /= 'X' then ok := false; assert false report "e3-truth: TB2 '1' got " & std_ulogic'image(r) severity error; end if;
    -- the first column mismatches: the 'Z' of column 1 is never reached
    r := VitalTruthTable(TB3, "00");
    if r /= '0' then ok := false; assert false report "e3-truth: TB3 '00' got " & std_ulogic'image(r) severity error; end if;
    -- the first column matches: column 1 is reached
    r := VitalTruthTable(TB3, "10");
    if r /= 'X' then ok := false; assert false report "e3-truth: TB3 '10' got " & std_ulogic'image(r) severity error; end if;
    assert ok report "e3-truth: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
