-- fsim: top=bf_vhdl_1987_function_purity top=e2_audit_vital_22(t) std=1987
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 2 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_vhdl_1987_function_purity ====
-- VHDL-1987 has no pure functions: one that reads a signal or variable declared outside it is legal there.
entity bf_vhdl_1987_function_purity is
end bf_vhdl_1987_function_purity;

architecture sim of bf_vhdl_1987_function_purity is
  signal s : integer := 4;
begin
  process
    variable outer : integer := 5;
    function f (x : integer) return integer is
    begin
      return x + outer + s;
    end f;
  begin
    assert f(1) = 10 severity failure;
    outer := 6;
    assert f(1) = 11 severity failure;
    assert false report "PASS" severity note;
    wait;
  end process;
end sim;


-- ==== e2_audit_vital_22 ====
-- IEEE Std 1076.4-1995 (VITAL 95) VITAL_Primitives: the logic-primitive functions have the same function semantics as the
-- 2000 package body (the 1995 prose, clause 9 "VITAL_Primitives", defines each primitive by its logic function over
-- std_ulogic with the default result map; the 2000 body 20340-20614 restates it). VitalTruthTable takes a CONSTANT DataIn
-- (1995 declaration; 2000 body 24049 has the same lookup rules). Checked in VHDL-87 syntax: AND2/OR2/XOR2/NAND2/NOR2/
-- XNOR2 over every pair of the nine values against the std_logic_1164 operators, VitalINV, VitalBUF, VitalMUX2 select
-- cases, and a one-row-per-case truth table.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_22 is
end;

architecture t of e2_audit_vital_22 is
begin
  process
    variable ok : boolean := true;
    variable r : std_ulogic;
    variable d : std_logic_vector(0 to 1);
  begin
    for a in std_ulogic loop
      for b in std_ulogic loop
        r := VitalAND2(a, b); ok := ok and (r = (a and b));
        assert r = (a and b) report "vital95: AND2 mismatch" severity error;
        r := VitalOR2(a, b); ok := ok and (r = (a or b));
        assert r = (a or b) report "vital95: OR2 mismatch" severity error;
        r := VitalXOR2(a, b); ok := ok and (r = (a xor b));
        assert r = (a xor b) report "vital95: XOR2 mismatch" severity error;
        r := VitalNAND2(a, b); ok := ok and (r = (a nand b));
        assert r = (a nand b) report "vital95: NAND2 mismatch" severity error;
        r := VitalNOR2(a, b); ok := ok and (r = (a nor b));
        assert r = (a nor b) report "vital95: NOR2 mismatch" severity error;
        r := VitalXNOR2(a, b); ok := ok and (r = (not (a xor b)));
        assert r = (not (a xor b)) report "vital95: XNOR2 mismatch" severity error;
      end loop;
      r := VitalINV(a); ok := ok and (r = (not a));
      assert r = (not a) report "vital95: INV mismatch" severity error;
      r := VitalBUF(a); ok := ok and (r = To_UX01(a));
      assert r = To_UX01(a) report "vital95: BUF mismatch" severity error;
    end loop;
    r := VitalMUX2('1', '0', '1'); ok := ok and (r = '1');
    assert r = '1' report "vital95: MUX2 sel 1" severity error;
    r := VitalMUX2('1', '0', 'X'); ok := ok and (r = 'X');
    assert r = 'X' report "vital95: MUX2 sel X differing" severity error;
    r := VitalMUX2('1', '1', 'X'); ok := ok and (r = '1');
    assert r = '1' report "vital95: MUX2 sel X equal" severity error;
    d := "1X";
    r := VitalTruthTable((('0', '-', '0'), ('-', '0', '0'), ('1', '1', '1'), ('-', '-', 'X')), d);
    ok := ok and (r = 'X');
    assert r = 'X' report "vital95: truth table 1X" severity error;
    d := "11";
    r := VitalTruthTable((('0', '-', '0'), ('-', '0', '0'), ('1', '1', '1'), ('-', '-', 'X')), d);
    ok := ok and (r = '1');
    assert r = '1' report "vital95: truth table 11" severity error;
    assert ok report "vital95: FAIL" severity error;
    assert not ok report "PASS" severity note;
    wait;
  end process;
end;
