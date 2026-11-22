-- fsim: top=e2_audit_vital_9(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.4 (VITAL_Primitives package body), function VitalTruthTable (both result overloads), body
-- 24049-24143 with TruthTableMatch 18258-18266, TruthTableOutMap 18238-18241, ValidTruthTableInput 18252-18256.
-- Rules derived from the body: DataIn is converted with To_X01 (U/Z/W/- -> X, L -> 0, H -> 1); rows are tried in order and
-- the first row whose every input symbol matches wins ('X' matches only an X input, '0'/'1' match that level, '-' matches
-- anything, 'B' matches 0 or 1 but not X); outputs map X->X, 0->0, 1->1, '-'->X, Z->Z; no matching row -> all X; the
-- vector result is (OutSize-1 downto 0) with the first output column leftmost; the std_logic overload returns the last
-- (rightmost) output column. Oracle o_tt transcribes the body; literal rows are hand-derived.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_9 is
end entity;

architecture t of e2_audit_vital_9 is
begin
  process
    variable ok : boolean := true;
    variable nf : integer := 0;
    constant IM : string := "UX01ZWLH-";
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
          assert false report "vital-tt: " & tag & " got " & img(got) & " expected " & img(exp) severity error;
        end if;
      end if;
    end procedure;
    procedure ckv(got, exp : std_logic_vector; tag : string) is
    begin
      if got'length /= exp'length or imv(got) /= imv(exp) then
        ok := false; nf := nf + 1;
        if nf <= 25 then
          assert false report "vital-tt: " & tag & " got " & imv(got) & " expected " & imv(exp) severity error;
        end if;
      end if;
    end procedure;
    -- (tables are written inline at each call: e1b2 rejects a named VitalTruthTableType constant, see e2_audit_vital_12)
    -- T_AND2 rows ('0','-','0') ('-','0','0') ('1','1','1') ('-','-','X'); T_MIX rows ('0','0','0','1') ('1','B','Z','-') ('X','-','X','0')
    -- ('B','X','1','Z') ('-','-','-','-'); T_ORD rows ('1','-','1') ('-','1','0') ('-','-','Z'); T_3 rows ('1','1','1','1') ('0','0','0','0')
    -- ('B','B','B','Z') ('X','X','X','-')
    -- oracle: body 24054-24118 for tables with a single output column (rows r, inputs n)
    function sym_match(x : std_ulogic; s : character) return boolean is
    begin
      case s is
        when 'X' => return x = 'X';
        when '0' => return x = '0';
        when '1' => return x = '1';
        when '-' => return true;
        when 'B' => return x = '0' or x = '1';
        when others => return false;
      end case;
    end function;
    function o_and2(d : std_logic_vector(0 to 1)) return std_ulogic is
      variable x : std_logic_vector(0 to 1) := To_X01(d);
    begin
      if sym_match(x(0), '0') then return '0'; end if;                              -- row 0
      if sym_match(x(1), '0') then return '0'; end if;                              -- row 1
      if sym_match(x(0), '1') and sym_match(x(1), '1') then return '1'; end if;     -- row 2
      return 'X';                                                                    -- row 3 ('-','-') -> 'X'
    end function;
    variable d2 : std_logic_vector(0 to 1);
    variable d3 : std_logic_vector(0 to 2);
    variable s1 : std_logic;
    variable v1 : std_logic_vector(0 downto 0);
    variable v2 : std_logic_vector(1 downto 0);
  begin
    -- hand-derived cases, T_AND2 (rows ('0','-','0') ('-','0','0') ('1','1','1') ('-','-','X'))
    d2 := "00"; s1 := VitalTruthTable((('0', '-', '0'), ('-', '0', '0'), ('1', '1', '1'), ('-', '-', 'X')), d2); ck(s1, '0', "AND2 00: row0 (24073-24092)");
    d2 := "0X"; s1 := VitalTruthTable((('0', '-', '0'), ('-', '0', '0'), ('1', '1', '1'), ('-', '-', 'X')), d2); ck(s1, '0', "AND2 0X: row0, '-' matches X");
    d2 := "X0"; s1 := VitalTruthTable((('0', '-', '0'), ('-', '0', '0'), ('1', '1', '1'), ('-', '-', 'X')), d2); ck(s1, '0', "AND2 X0: row0 no ('0' vs X), row1 yes");
    d2 := "11"; s1 := VitalTruthTable((('0', '-', '0'), ('-', '0', '0'), ('1', '1', '1'), ('-', '-', 'X')), d2); ck(s1, '1', "AND2 11: row2");
    d2 := "1X"; s1 := VitalTruthTable((('0', '-', '0'), ('-', '0', '0'), ('1', '1', '1'), ('-', '-', 'X')), d2); ck(s1, 'X', "AND2 1X: rows 0-2 fail, row3 '-' -> X (map '-'->'X', 18241)");
    d2 := "XX"; s1 := VitalTruthTable((('0', '-', '0'), ('-', '0', '0'), ('1', '1', '1'), ('-', '-', 'X')), d2); ck(s1, 'X', "AND2 XX -> row3");
    d2 := "UU"; s1 := VitalTruthTable((('0', '-', '0'), ('-', '0', '0'), ('1', '1', '1'), ('-', '-', 'X')), d2); ck(s1, 'X', "AND2 UU: To_X01 -> XX -> row3");
    d2 := "LH"; s1 := VitalTruthTable((('0', '-', '0'), ('-', '0', '0'), ('1', '1', '1'), ('-', '-', 'X')), d2); ck(s1, '0', "AND2 LH: L->0 -> row0");
    d2 := "HH"; s1 := VitalTruthTable((('0', '-', '0'), ('-', '0', '0'), ('1', '1', '1'), ('-', '-', 'X')), d2); ck(s1, '1', "AND2 HH: H->1 -> row2");
    d2 := "1Z"; s1 := VitalTruthTable((('0', '-', '0'), ('-', '0', '0'), ('1', '1', '1'), ('-', '-', 'X')), d2); ck(s1, 'X', "AND2 1Z: Z->X -> row3");
    d2 := "W0"; s1 := VitalTruthTable((('0', '-', '0'), ('-', '0', '0'), ('1', '1', '1'), ('-', '-', 'X')), d2); ck(s1, '0', "AND2 W0: row1");
    for a in std_ulogic loop for b in std_ulogic loop
      d2 := a & b; s1 := VitalTruthTable((('0', '-', '0'), ('-', '0', '0'), ('1', '1', '1'), ('-', '-', 'X')), d2);
      ck(s1, o_and2(d2), "AND2 " & imv(d2));
      v1 := VitalTruthTable((('0', '-', '0'), ('-', '0', '0'), ('1', '1', '1'), ('-', '-', 'X')), d2);
      ck(v1(0), o_and2(d2), "AND2 vec " & imv(d2));
    end loop; end loop;
    -- T_MIX: rows ('0','0','0','1') ('1','B','Z','-') ('X','-','X','0') ('B','X','1','Z') ('-','-','-','-'); 2 inputs, 2 outputs
    d2 := "00"; v2 := VitalTruthTable((('0', '0', '0', '1'), ('1', 'B', 'Z', '-'), ('X', '-', 'X', '0'), ('B', 'X', '1', 'Z'), ('-', '-', '-', '-')), d2); ckv(v2, "01", "MIX 00 -> row0 outputs 0,1 (first column leftmost, 24081-24085)");
    d2 := "10"; v2 := VitalTruthTable((('0', '0', '0', '1'), ('1', 'B', 'Z', '-'), ('X', '-', 'X', '0'), ('B', 'X', '1', 'Z'), ('-', '-', '-', '-')), d2); ckv(v2, "ZX", "MIX 10 -> row1: B matches 0; outputs Z,'-'->X");
    d2 := "11"; v2 := VitalTruthTable((('0', '0', '0', '1'), ('1', 'B', 'Z', '-'), ('X', '-', 'X', '0'), ('B', 'X', '1', 'Z'), ('-', '-', '-', '-')), d2); ckv(v2, "ZX", "MIX 11 -> row1: B matches 1");
    d2 := "X1"; v2 := VitalTruthTable((('0', '0', '0', '1'), ('1', 'B', 'Z', '-'), ('X', '-', 'X', '0'), ('B', 'X', '1', 'Z'), ('-', '-', '-', '-')), d2); ckv(v2, "X0", "MIX X1 -> row2 (X matches X, '-' second)");
    d2 := "XX"; v2 := VitalTruthTable((('0', '0', '0', '1'), ('1', 'B', 'Z', '-'), ('X', '-', 'X', '0'), ('B', 'X', '1', 'Z'), ('-', '-', '-', '-')), d2); ckv(v2, "X0", "MIX XX -> row2");
    d2 := "1X"; v2 := VitalTruthTable((('0', '0', '0', '1'), ('1', 'B', 'Z', '-'), ('X', '-', 'X', '0'), ('B', 'X', '1', 'Z'), ('-', '-', '-', '-')), d2); ckv(v2, "1Z", "MIX 1X: row1 B vs X fails; row2 X vs 1 fails; row3 B,X match -> 1,Z");
    d2 := "0X"; v2 := VitalTruthTable((('0', '0', '0', '1'), ('1', 'B', 'Z', '-'), ('X', '-', 'X', '0'), ('B', 'X', '1', 'Z'), ('-', '-', '-', '-')), d2); ckv(v2, "1Z", "MIX 0X -> row3");
    d2 := "01"; v2 := VitalTruthTable((('0', '0', '0', '1'), ('1', 'B', 'Z', '-'), ('X', '-', 'X', '0'), ('B', 'X', '1', 'Z'), ('-', '-', '-', '-')), d2); ckv(v2, "XX", "MIX 01: no earlier row; row4 outputs '-' -> X,X");
    d2 := "HL"; v2 := VitalTruthTable((('0', '0', '0', '1'), ('1', 'B', 'Z', '-'), ('X', '-', 'X', '0'), ('B', 'X', '1', 'Z'), ('-', '-', '-', '-')), d2); ckv(v2, "ZX", "MIX HL -> 10 -> row1");
    d2 := "UZ"; v2 := VitalTruthTable((('0', '0', '0', '1'), ('1', 'B', 'Z', '-'), ('X', '-', 'X', '0'), ('B', 'X', '1', 'Z'), ('-', '-', '-', '-')), d2); ckv(v2, "X0", "MIX UZ -> XX -> row2");
    -- T_ORD: first matching row wins
    d2 := "11"; s1 := VitalTruthTable((('1', '-', '1'), ('-', '1', '0'), ('-', '-', 'Z')), d2); ck(s1, '1', "ORD 11 -> row0");
    d2 := "01"; s1 := VitalTruthTable((('1', '-', '1'), ('-', '1', '0'), ('-', '-', 'Z')), d2); ck(s1, '0', "ORD 01 -> row1");
    d2 := "00"; s1 := VitalTruthTable((('1', '-', '1'), ('-', '1', '0'), ('-', '-', 'Z')), d2); ck(s1, 'Z', "ORD 00 -> row2 output Z (18241 maps Z->Z)");
    d2 := "XX"; s1 := VitalTruthTable((('1', '-', '1'), ('-', '1', '0'), ('-', '-', 'Z')), d2); ck(s1, 'Z', "ORD XX -> row2");
    d2 := "X1"; s1 := VitalTruthTable((('1', '-', '1'), ('-', '1', '0'), ('-', '-', 'Z')), d2); ck(s1, '0', "ORD X1 -> row1 ('-' matches X)");
    -- T_3: three inputs, one output
    d3 := "111"; v1 := VitalTruthTable((('1', '1', '1', '1'), ('0', '0', '0', '0'), ('B', 'B', 'B', 'Z'), ('X', 'X', 'X', '-')), d3); ck(v1(0), '1', "3 111 -> row0 '1'");
    d3 := "000"; v1 := VitalTruthTable((('1', '1', '1', '1'), ('0', '0', '0', '0'), ('B', 'B', 'B', 'Z'), ('X', 'X', 'X', '-')), d3); ck(v1(0), '0', "3 000 -> row1 '0'");
    d3 := "010"; v1 := VitalTruthTable((('1', '1', '1', '1'), ('0', '0', '0', '0'), ('B', 'B', 'B', 'Z'), ('X', 'X', 'X', '-')), d3); ck(v1(0), 'Z', "3 010 -> row2 B,B,B output Z");
    d3 := "XXX"; v1 := VitalTruthTable((('1', '1', '1', '1'), ('0', '0', '0', '0'), ('B', 'B', 'B', 'Z'), ('X', 'X', 'X', '-')), d3); ck(v1(0), 'X', "3 XXX -> row3 output '-'->X");
    d3 := "X01"; v1 := VitalTruthTable((('1', '1', '1', '1'), ('0', '0', '0', '0'), ('B', 'B', 'B', 'Z'), ('X', 'X', 'X', '-')), d3); ck(v1(0), 'X', "3 X01 -> no match -> default X (24057)");
    d3 := "1HL"; v1 := VitalTruthTable((('1', '1', '1', '1'), ('0', '0', '0', '0'), ('B', 'B', 'B', 'Z'), ('X', 'X', 'X', '-')), d3); ck(v1(0), 'Z', "3 1HL -> 110 -> row2");
    assert ok report "vital-tt: FAIL (" & integer'image(nf) & " mismatches)" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
