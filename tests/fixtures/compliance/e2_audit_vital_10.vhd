-- fsim: top=e2_audit_vital_10(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.4 (VITAL_Primitives package body), procedure VitalStateTable (variable forms, body 24192-24275)
-- with StateTableLookUp 19045-19109, StateMatch 18991-19019, StateTableMatch 18305-18364, StateTableOutMap 18245-18249,
-- ValidStateTableInput 18270-18280, ValidStateTableState 18282-18292. The data inputs, previous inputs and present state
-- are converted with To_X01; a row matches when every input column matches (last, present) per StateTableMatch and every
-- state column matches (lastvalue 'X', present state) with a state symbol in {X,0,1,-,B}; the first matching row supplies
-- the outputs: X->X, 0->0, 1->1, '-'->X, Z->Z, S->the present state (To_X01Z of the previous output), anything else is an
-- ErrOutSym error and X; no matching row -> X. PreviousDataIn is updated to the converted DataIn after each call.
-- Section 1 probes every legal input symbol against the (last,present) matrix 18307-18363 (read row by row into the
-- EXPS strings: order last X,0,1 x present X,0,1); section 2 output symbols; section 3 a D flip-flop, a 2-bit Gray
-- counter (NumStates => 2) and an unmatched state. Tables are written inline (e1b2 needs literal aggregates).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_10 is
end entity;

architecture t of e2_audit_vital_10 is
begin
  process
    variable ok : boolean := true;
    variable nf : integer := 0;
    constant IM : string := "UX01ZWLH-";
    constant X01V : std_logic_vector(1 to 3) := "X01";
    type exp_t is array (0 to 21) of std_logic_vector(1 to 9);
    constant EXPS : exp_t := (
      "000001000",
      "000000010",
      "001001000",
      "010000010",
      "000100000",
      "000000100",
      "000101000",
      "000000110",
      "001101000",
      "010000110",
      "001000000",
      "010000000",
      "011000000",
      "001100000",
      "010000100",
      "011101110",
      "100100100",
      "010010010",
      "001001001",
      "111111111",
      "011011011",
      "000010001");
    function img(x : std_ulogic) return string is
    begin
      return IM(std_ulogic'pos(x) + 1 to std_ulogic'pos(x) + 1);
    end function;
    function imv(v : std_logic_vector) return string is
      variable s : string(1 to v'length);
      variable k : integer := 0;
    begin
      for i in v'range loop k := k + 1; s(k) := IM(std_ulogic'pos(v(i)) + 1); end loop;
      return s;
    end function;
    procedure ck(got, exp : std_ulogic; tag : string) is
    begin
      if got /= exp then
        ok := false; nf := nf + 1;
        if nf <= 25 then
          assert false report "vital-st: " & tag & " got " & img(got) & " expected " & img(exp) severity error;
        end if;
      end if;
    end procedure;
    procedure ckv(got, exp : std_logic_vector; tag : string) is
    begin
      if got'length /= exp'length or imv(got) /= imv(exp) then
        ok := false; nf := nf + 1;
        if nf <= 25 then
          assert false report "vital-st: " & tag & " got " & imv(got) & " expected " & imv(exp) severity error;
        end if;
      end if;
    end procedure;
    variable q : std_logic;
    variable qv : std_logic_vector(0 to 1);
    variable prev : std_logic_vector(0 to 0);
    variable prev2 : std_logic_vector(0 to 1);
    variable din : std_logic_vector(0 to 0);
    variable din2 : std_logic_vector(0 to 1);
  begin
    -- section 1: input symbol probes. Rows (SYM,'-','1') ('-','-','0'): result '1' iff SYM matches (last,present).
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('/', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(0)(3 * (pp - 1) + cc), "sym / last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('\', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(1)(3 * (pp - 1) + cc), "sym \ last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('P', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(2)(3 * (pp - 1) + cc), "sym P last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('N', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(3)(3 * (pp - 1) + cc), "sym N last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('r', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(4)(3 * (pp - 1) + cc), "sym r last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('f', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(5)(3 * (pp - 1) + cc), "sym f last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('p', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(6)(3 * (pp - 1) + cc), "sym p last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('n', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(7)(3 * (pp - 1) + cc), "sym n last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('R', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(8)(3 * (pp - 1) + cc), "sym R last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('F', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(9)(3 * (pp - 1) + cc), "sym F last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('^', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(10)(3 * (pp - 1) + cc), "sym ^ last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('v', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(11)(3 * (pp - 1) + cc), "sym v last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('E', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(12)(3 * (pp - 1) + cc), "sym E last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('A', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(13)(3 * (pp - 1) + cc), "sym A last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('D', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(14)(3 * (pp - 1) + cc), "sym D last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('*', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(15)(3 * (pp - 1) + cc), "sym * last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('X', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(16)(3 * (pp - 1) + cc), "sym X last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('0', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(17)(3 * (pp - 1) + cc), "sym 0 last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('1', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(18)(3 * (pp - 1) + cc), "sym 1 last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(19)(3 * (pp - 1) + cc), "sym - last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('B', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(20)(3 * (pp - 1) + cc), "sym B last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('S', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(21)(3 * (pp - 1) + cc), "sym S last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    -- previous-input update (24250-24251) and To_X01 conversion of DataIn / PreviousDataIn
    prev := "0"; din := "H"; q := '0';
    VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('/', '-', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "H after 0 is a rising edge (To_X01)"); ckv(prev, "1", "prev updated to To_X01(DataIn)");
    prev := "H"; din := "L"; q := '0';
    VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('\', '-', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "L after H is a falling edge"); ckv(prev, "0", "prev updated");
    prev := "U"; din := "1"; q := '0';
    VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('R', '-', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "1 after U (U->X) matches R: (X,1) symbols P R ^ E A * 1 - B (18319-18324)");
    -- section 2: state column symbols against the present state (lastvalue X): X matches X, 0 matches 0, 1 matches 1,
    -- '-' any, 'B' 0 or 1 (state symbols 18282-18292); the present state is To_X01(Result)
    prev := "0"; din := "0";
    q := 'X'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', 'X', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "state X matches X");
    q := 'U'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', 'X', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "state U converts to X and matches X");
    q := '0'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', 'X', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '0', "state 0 does not match X");
    q := 'L'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '0', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "state L converts to 0 and matches 0");
    q := 'H'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '1', '0'), ('-', '-', '1')), DataIn => din);
    ck(q, '0', "state H converts to 1 and matches 1");
    q := 'X'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', 'B', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '0', "state X does not match B");
    q := '1'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', 'B', '0'), ('-', '-', '1')), DataIn => din);
    ck(q, '0', "state 1 matches B");
    -- section 2b: output symbols (StateTableOutMap 18245-18249; S keeps the present state, To_X01Z)
    q := '1'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', 'X'), ('-', '-', '0')), DataIn => din);
    ck(q, 'X', "output X");
    q := '1'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', '0'), ('-', '-', '1')), DataIn => din);
    ck(q, '0', "output 0");
    q := '0'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "output 1");
    q := '1'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', '-'), ('-', '-', '0')), DataIn => din);
    ck(q, 'X', "output '-' maps to X");
    q := '1'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', 'Z'), ('-', '-', '0')), DataIn => din);
    ck(q, 'Z', "output Z");
    q := '1'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', 'S'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "output S keeps state 1");
    q := 'L'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', 'S'), ('-', '-', '1')), DataIn => din);
    ck(q, '0', "output S with state L -> To_X01Z(0) = 0");
    q := 'U'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', 'S'), ('-', '-', '1')), DataIn => din);
    ck(q, 'X', "output S with state U -> X");
    q := '1'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('1', '-', '1'), ('1', '-', '0')), DataIn => din);
    ck(q, 'X', "no row matches (din 0) -> X (19107-19108)");
    -- section 3: D flip-flop, columns (CLK, D, state, next); rows ('/','0','-','0') ('/','1','-','1') ('/','-','-','X')
    -- ('X','-','-','X') ('-','-','-','S')
    prev2 := "00"; q := '0';
    din2 := "01"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, '0', "dff clk 0 d 1: hold 0"); ckv(prev2, "01", "dff prev");
    din2 := "11"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, '1', "dff rising edge with d 1 -> 1");
    din2 := "10"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, '1', "dff clk stays 1, d falls: hold 1");
    din2 := "00"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, '1', "dff falling clk: hold 1");
    din2 := "10"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, '0', "dff rising edge with d 0 -> 0");
    din2 := "1X"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, '0', "dff clk steady 1, d X: hold 0");
    din2 := "0X"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, '0', "dff clk falls: hold 0");
    din2 := "1X"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, 'X', "dff rising edge with d X -> row 3 -> X");
    din2 := "XX"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, 'X', "dff clk X -> row 4 -> X");
    din2 := "01"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, 'X', "dff clk X->0 is not '/': hold (state X stays X via S)");
    -- 2-bit Gray counter: inputs CLK; state bits s0 s1; outputs n0 n1 (NumStates => 2, vector Result)
    prev := "0"; qv := "00";
    for step in 1 to 6 loop
      din := "1"; VitalStateTable(Result => qv, PreviousDataIn => prev, StateTable => (('/', '0', '0', '0', '1'), ('/', '0', '1', '1', '1'), ('/', '1', '1', '1', '0'), ('/', '1', '0', '0', '0'), ('-', '-', '-', 'S', 'S')), DataIn => din, NumStates => 2);
      if step = 1 then ckv(qv, "01", "gray step 1"); end if;
      if step = 2 then ckv(qv, "11", "gray step 2: 01 -> 11 (the second row)"); end if;
      if step = 3 then ckv(qv, "10", "gray step 3"); end if;
      if step = 4 then ckv(qv, "00", "gray step 4"); end if;
      if step = 5 then ckv(qv, "01", "gray step 5"); end if;
      if step = 6 then ckv(qv, "11", "gray step 6"); end if;
      din := "0"; VitalStateTable(Result => qv, PreviousDataIn => prev, StateTable => (('/', '0', '0', '0', '1'), ('/', '0', '1', '1', '1'), ('/', '1', '1', '1', '0'), ('/', '1', '0', '0', '0'), ('-', '-', '-', 'S', 'S')), DataIn => din, NumStates => 2);
    end loop;
    qv := "XX"; din := "1"; prev := "0";
    VitalStateTable(Result => qv, PreviousDataIn => prev, StateTable => (('/', '0', '0', '0', '1'), ('/', '0', '1', '1', '1'), ('/', '1', '1', '1', '0'), ('/', '1', '0', '0', '0'), ('-', '-', '-', 'S', 'S')), DataIn => din, NumStates => 2);
    ckv(qv, "XX", "gray unmatched state XX: earlier rows fail, hold row keeps XX");
    assert ok report "vital-st: FAIL (" & integer'image(nf) & " mismatches)" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
