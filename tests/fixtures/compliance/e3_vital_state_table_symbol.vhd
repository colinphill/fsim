-- fsim: top=e3_vital_state_table_symbol(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 13.4 (VITAL_Primitives body, VitalStateTable): StateMatch
-- reports an input column symbol 'Z' (ValidStateTableInput) as ERROR
-- "VitalStateTable: Illegal symbol in the input portion of a Truth/State
-- table." and a present-state column symbol other than X 0 1 - B
-- (ValidStateTableState) as ERROR "VitalStateTable: Illegal symbol in the
-- state portion of a State table.", each followed by the symbol, when the
-- search reaches that column (every earlier column of the row matched and no
-- earlier row matched). The row does not match and StateTableLookUp goes on
-- with the next row (it exits RowLoop before testing Err). A row the search
-- never reaches reports nothing, and an illegal output symbol of a row after
-- the matching row reports nothing either. The run prints exactly the ERROR
-- reports of e3_vital_state_table_symbol.expected-errors and then PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e3_vital_state_table_symbol is
end entity;

architecture t of e3_vital_state_table_symbol is
begin
  process
    variable ok : boolean := true;
    variable q : std_logic := '0';
    variable prev : std_logic_vector(0 to 1) := "00";
  begin
    -- 'Z' reached in the first row: ErrInpSym, the second row matches ('0')
    VitalStateTable(Result => q, PreviousDataIn => prev,
        StateTable => (('Z', '-', '-', '1'), ('1', '1', '-', '0')), DataIn => "11");
    if q /= '0' then ok := false; assert false report "e3-sym: reached input got " & std_ulogic'image(q) severity error; end if;
    -- 'Z' after a column that does not match: not reached, no report
    VitalStateTable(Result => q, PreviousDataIn => prev,
        StateTable => (('0', 'Z', '-', '1'), ('1', '1', '-', '1')), DataIn => "11");
    if q /= '1' then ok := false; assert false report "e3-sym: unreached input got " & std_ulogic'image(q) severity error; end if;
    -- 'S' in the present-state column: ErrStaSym, the second row matches
    VitalStateTable(Result => q, PreviousDataIn => prev,
        StateTable => (('1', '1', 'S', '0'), ('-', '-', '-', '0')), DataIn => "11");
    if q /= '0' then ok := false; assert false report "e3-sym: state got " & std_ulogic'image(q) severity error; end if;
    -- an earlier row matches: the later 'Z' row is never searched
    VitalStateTable(Result => q, PreviousDataIn => prev,
        StateTable => (('1', '1', '-', '1'), ('Z', '-', '-', '0')), DataIn => "11");
    if q /= '1' then ok := false; assert false report "e3-sym: earlier match got " & std_ulogic'image(q) severity error; end if;
    -- an earlier row matches: the later row's illegal output 'B' reports nothing
    VitalStateTable(Result => q, PreviousDataIn => prev,
        StateTable => (('1', '1', '-', '0'), ('1', '1', '-', 'B')), DataIn => "11");
    if q /= '0' then ok := false; assert false report "e3-sym: earlier output match got " & std_ulogic'image(q) severity error; end if;
    assert ok report "e3-sym: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
