-- fsim: top=e2_audit_vital_24(t) top=e2_audit_vital_26(t) top=e2_audit_vital_27(t) top=e2_audit_vital_3(t) top=e2_audit_vital_4(t) top=e2_audit_vital_5(t) top=e2_audit_vital_6(t) top=e2_audit_vital_7(t) top=e2_audit_vital_8(t) top=e2_audit_vital_9(t) top=bf_vhdl_wait_until_call_timeout top=vhdl_wait_on_stored_names_20261128(sim) top=vhdl_weak_constant_compares_20261209(sim) top=bf_vhdl_wide_signal_element_commits std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 14 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== e2_audit_vital_24 ====
-- Item 8 of the A6 audit: a VitalTruthTableType(0 to n, 0 to m) named constant and `td := VitalTimingDataInit;` must
-- elaborate (no stored_subtype_type_identity internal error). IEEE 1076.4-2000 13.4 (VitalTruthTable :24060-24112;
-- TruthTableMatch :18240-18250): DataIn "11" matches row 0 (output '1'); "10" matches row 1 ('-' inputs match all:
-- output '0'); VitalTimingDataInit is the record default of 13.2.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_24 is
end entity;

architecture t of e2_audit_vital_24 is
  constant TT : VitalTruthTableType(0 to 1, 0 to 2) := (('1', '1', '1'), ('-', '-', '0'));
begin
  process
    variable ok : boolean := true;
    variable td : VitalTimingDataType;
    variable r : std_logic;
  begin
    td := VitalTimingDataInit;
    r := VitalTruthTable(TT, "11");
    if r /= '1' then ok := false; assert false report "vital-24: TT(11) got " & std_ulogic'image(r) severity error; end if;
    r := VitalTruthTable(TT, "10");
    if r /= '0' then ok := false; assert false report "vital-24: TT(10) got " & std_ulogic'image(r) severity error; end if;
    r := VitalTruthTable(TT, "0X");
    if r /= '0' then ok := false; assert false report "vital-24: TT(0X) got " & std_ulogic'image(r) severity error; end if;
    assert ok report "vital-24: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_26 ====
-- IEEE 1076.4-2000 13.4 concurrent VitalMUX4 with all select delays zero and
-- non-zero data delays. The printed body's misplaced ELSE (:23360-23690)
-- would leave q undriven (xsim: q stays 'U'); the owner ruled 11-21 for the
-- evident intent (docs/lrm-compliance-notes.md): the ordinary schedule model
-- with the data delays. Data "0100" with select "10" selects d(2) = '1' at
-- time 0, so q becomes '1' after the 3 ns data delay; d(2) falls at 6 ns, so
-- q becomes '0' at 9 ns.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_26 is
end entity;

architecture t of e2_audit_vital_26 is
  signal d : std_logic_vector(3 downto 0) := "UUUU";
  signal s : std_logic_vector(1 downto 0) := "UU";
  signal q : std_ulogic;
begin
  g : VitalMUX4(q, d, s,
                tpd_data_q => ((3 ns, 3 ns), (3 ns, 3 ns), (3 ns, 3 ns), (3 ns, 3 ns)),
                tpd_dsel_q => ((0 ns, 0 ns), (0 ns, 0 ns)));

  process
    variable ok : boolean := true;
    procedure chk (constant tag : in string; constant want : in std_ulogic) is
    begin
      if q /= want then
        ok := false;
        assert false report "vital-26: " & tag & " got " & std_ulogic'image(q)
          severity error;
      end if;
    end procedure;
  begin
    d <= "0100"; s <= "10";
    wait for 1 ns;  chk("q at 1 ns", 'U');
    wait for 5 ns;  chk("q at 6 ns", '1');
    d <= "0000";
    wait for 1 ns;  chk("q at 7 ns", '1');
    wait for 5 ns;  chk("q at 12 ns", '0');
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_27 ====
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


-- ==== e2_audit_vital_3 ====
-- IEEE 1076.4-2000 clause 13.4 (VITAL_Primitives package body), logic-primitive FUNCTIONS: VitalBUF/IDENT/INV/BUFIF0/BUFIF1/INVIF0/INVIF1, body 20537-20614. Expected values: literal spot checks derived by hand from the body (vital2000.txt line numbers in
-- the comments), plus exhaustive sweeps against oracle functions transcribed from the cited body lines (the oracles use
-- std_logic_1164 operators exactly as the body does). The default ResultMap is the identity on UX01 (declaration
-- ('U','X','0','1')); custom maps check the ResultMap indexing.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_3 is
end entity;

architecture t of e2_audit_vital_3 is
begin
  process
    variable ok : boolean := true;
    variable nf : integer := 0;
    constant IM : string := "UX01ZWLH-";
    constant MAPL : VitalResultMapType := ('U', 'X', 'L', 'H');   -- custom: 0->L, 1->H
    constant MAPS : VitalResultMapType := ('X', 'U', '1', '0');   -- custom: swap
    constant MAPZ : VitalResultZMapType := ('U', 'X', 'L', 'H', 'W');
    constant nullv : std_logic_vector(1 to 0) := (others => '0');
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
          assert false report "vital-prim: " & tag & " got " & img(got) & " expected " & img(exp) severity error;
        end if;
      end if;
    end procedure;
    procedure ckv(got, exp : std_logic_vector; tag : string) is
    begin
      if got'length /= exp'length or imv(got) /= imv(exp) then
        ok := false; nf := nf + 1;
        if nf <= 25 then
          assert false report "vital-prim: " & tag & " got " & imv(got) & " expected " & imv(exp) severity error;
        end if;
      end if;
    end procedure;
    function mp(v : std_ulogic; m : VitalResultMapType) return std_ulogic is
    begin
      return m(v);
    end function;
    function mpz(v : std_ulogic; m : VitalResultZMapType) return std_ulogic is
    begin
      return m(v);
    end function;
    -- oracle: body 18373-18374 cvt_to_ux01z (U X 0 1 Z W L H - -> U X 0 1 Z X 0 1 X)
    function cvt(x : std_ulogic) return std_ulogic is
      constant t : std_logic_vector(0 to 8) := "UX01ZX01X";
    begin
      return t(std_ulogic'pos(x));
    end function;
    -- oracle: body 20247-20253 .. 20303-20309 (n-bit gates fold with and/or/xor, start '1' for AND/NAND else '0')
    function o_fold(d : std_logic_vector; kind : integer) return UX01 is
      variable r : UX01;
    begin
      if kind = 0 or kind = 3 then r := '1'; else r := '0'; end if;
      for i in d'range loop
        if kind = 0 or kind = 3 then r := r and d(i);
        elsif kind = 1 or kind = 4 then r := r or d(i);
        else r := r xor d(i); end if;
      end loop;
      return r;
    end function;
    -- oracle: body 20772-20838 (decoders), 20841-20862 (n-bit decoder: recursive split on the MSB)
    function o_dec(d : std_logic_vector; en : std_ulogic; m : VitalResultMapType) return std_logic_vector is
      constant dm : integer := d'length - 1;
      variable a : std_logic_vector(dm downto 0) := d;
      variable r2 : std_logic_vector(1 downto 0);
      variable r4 : std_logic_vector(3 downto 0);
      variable r8 : std_logic_vector(7 downto 0);
    begin
      if d'length = 1 then
        r2(1) := m(en and a(0)); r2(0) := m(en and (not a(0))); return r2;
      elsif d'length = 2 then
        r4(3) := m(en and a(1) and a(0)); r4(2) := m(en and a(1) and (not a(0)));
        r4(1) := m(en and (not a(1)) and a(0)); r4(0) := m(en and (not a(1)) and (not a(0))); return r4;
      elsif d'length = 3 then
        r8(7) := a(2) and a(1) and a(0);       r8(6) := a(2) and a(1) and (not a(0));
        r8(5) := a(2) and (not a(1)) and a(0); r8(4) := a(2) and (not a(1)) and (not a(0));
        r8(3) := (not a(2)) and a(1) and a(0); r8(2) := (not a(2)) and a(1) and (not a(0));
        r8(1) := (not a(2)) and (not a(1)) and a(0); r8(0) := (not a(2)) and (not a(1)) and (not a(0));
        for k in 0 to 7 loop r8(k) := m(en and r8(k)); end loop;
        return r8;
      else
        return o_dec(a(dm - 1 downto 0), en and a(dm), m) & o_dec(a(dm - 1 downto 0), en and (not a(dm)), m);
      end if;
    end function;
    -- oracle: body 20626-20639 / VitalSame 19254-19262
    function o_same(a, b : std_ulogic) return std_ulogic is
    begin
      if To_UX01(a) = To_UX01(b) then return To_UX01(a); else return 'X'; end if;
    end function;
    function o_mux2(d1, d0, s : std_ulogic) return std_ulogic is
    begin
      case To_X01(s) is
        when '0' => return To_UX01(d0);
        when '1' => return To_UX01(d1);
        when others => return o_same(d1, d0);
      end case;
    end function;
    function o_mux4(d : std_logic_vector(3 downto 0); s : std_logic_vector(1 downto 0)) return std_ulogic is
      variable sl : std_logic_vector(1 downto 0) := To_X01(s);
    begin
      case sl is
        when "00" => return To_UX01(d(0));
        when "01" => return To_UX01(d(1));
        when "10" => return To_UX01(d(2));
        when "11" => return To_UX01(d(3));
        when "0X" => return o_same(d(1), d(0));
        when "1X" => return o_same(d(2), d(3));
        when "X0" => return o_same(d(2), d(0));
        when "X1" => return o_same(d(3), d(1));
        when others => return o_same(o_same(d(3), d(2)), o_same(d(1), d(0)));
      end case;
    end function;
    function o_mux8(d : std_logic_vector(7 downto 0); s : std_logic_vector(2 downto 0)) return std_ulogic is
    begin
      case To_X01(s(2)) is
        when '0' => return o_mux4(d(3 downto 0), s(1 downto 0));
        when '1' => return o_mux4(d(7 downto 4), s(1 downto 0));
        when others => return o_same(o_mux4(d(3 downto 0), s(1 downto 0)), o_mux4(d(7 downto 4), s(1 downto 0)));
      end case;
    end function;
    -- oracle: body 20688-20735 (VInterMux) on 1-based descending aliases
    function o_inter(d : std_logic_vector; s : std_logic_vector) return std_ulogic is
      constant sm : integer := s'length;
      constant dh : integer := d'length;
      constant dl : integer := d'length / 2;
      variable da : std_logic_vector(d'length downto 1) := d;
      variable sa : std_logic_vector(s'length downto 1) := s;
    begin
      if s'length = 1 then return o_mux2(da(2), da(1), sa(1));
      elsif s'length = 2 then return o_mux4(da, sa);
      elsif s'length > 2 then
        case To_X01(sa(sm)) is
          when '0' => return o_inter(da(dl downto 1), sa(sm - 1 downto 1));
          when '1' => return o_inter(da(dh downto dl + 1), sa(sm - 1 downto 1));
          when others => return o_same(o_inter(da(dl downto 1), sa(sm - 1 downto 1)),
                                       o_inter(da(dh downto dl + 1), sa(sm - 1 downto 1)));
        end case;
      else return 'X';
      end if;
    end function;
    -- oracle: body 20744-20760 (VitalMUX: pad to 2**sel elements with 'X', or take the low 2**sel elements)
    function o_mux(d : std_logic_vector; s : std_logic_vector) return std_ulogic is
      constant msb : integer := 2 ** s'length;
      variable da : std_logic_vector(d'length downto 1) := d;
      variable sa : std_logic_vector(s'length downto 1) := s;
      variable l : std_logic_vector(msb downto 1) := (others => 'X');
    begin
      if d'length <= msb then
        for i in d'length downto 1 loop l(i) := da(i); end loop;
      else
        for i in msb downto 1 loop l(i) := da(i); end loop;
      end if;
      return o_inter(l, sa);
    end function;
    -- oracle: body 18180-18227 (BufIf/InvIf tables, enable row / data column); lvl = the active enable level
    function o_bufif(en, d : std_ulogic; inv : boolean; lvl : std_ulogic) return std_ulogic is
      variable v : std_ulogic;
    begin
      if en = 'U' then return 'U'; end if;
      if (lvl = '0' and (en = '1' or en = 'H')) or (lvl = '1' and (en = '0' or en = 'L')) then return 'Z'; end if;
      if (lvl = '0' and (en = '0' or en = 'L')) or (lvl = '1' and (en = '1' or en = 'H')) then
        if d = '1' or d = 'H' then v := '1';
        elsif d = '0' or d = 'L' then v := '0';
        elsif d = 'U' then return 'U';
        else return 'X'; end if;
        if inv then
          if v = '1' then return '0'; else return '1'; end if;
        end if;
        return v;
      end if;
      return 'X';
    end function;
    variable v1 : std_logic_vector(0 downto 0);
    variable v2 : std_logic_vector(1 downto 0);
    variable v3 : std_logic_vector(2 downto 0);
    variable v4 : std_logic_vector(3 downto 0);
    variable v5 : std_logic_vector(4 downto 0);
    variable v8 : std_logic_vector(7 downto 0);
    variable q : integer;
  begin
    -- ---- buffers / inverters / tri-state (body 20537-20614, tables 18180-18227, cvt_to_ux01z 18373) ----
    ck(VitalBUF('H'), '1', "BUF H (To_UX01)"); ck(VitalBUF('L'), '0', "BUF L");
    ck(VitalBUF('Z'), 'X', "BUF Z"); ck(VitalBUF('U'), 'U', "BUF U"); ck(VitalBUF('-'), 'X', "BUF -");
    ck(VitalBUF('1', MAPL), 'H', "BUF 1 MAPL");
    ck(VitalIDENT('Z'), 'Z', "IDENT Z (cvt table index Z -> Z, 18374)"); ck(VitalIDENT('W'), 'X', "IDENT W");
    ck(VitalIDENT('H'), '1', "IDENT H"); ck(VitalIDENT('-'), 'X', "IDENT -"); ck(VitalIDENT('U'), 'U', "IDENT U");
    ck(VitalINV('H'), '0', "INV H (NOT H = 0, 20584)"); ck(VitalINV('L'), '1', "INV L");
    ck(VitalINV('Z'), 'X', "INV Z"); ck(VitalINV('U'), 'U', "INV U"); ck(VitalINV('0', MAPL), 'H', "INV 0 MAPL");
    ck(VitalBUFIF0('1', '0'), '1', "BUFIF0 data1 en0 (18183-18186)"); ck(VitalBUFIF0('1', '1'), 'Z', "BUFIF0 en1 -> Z");
    ck(VitalBUFIF0('1', 'U'), 'U', "BUFIF0 en U -> U"); ck(VitalBUFIF0('1', 'X'), 'X', "BUFIF0 en X -> X");
    ck(VitalBUFIF0('1', 'Z'), 'X', "BUFIF0 en Z -> X (OTHERS)"); ck(VitalBUFIF0('U', 'L'), 'U', "BUFIF0 data U en L -> U");
    ck(VitalBUFIF0('-', '0'), 'X', "BUFIF0 data - -> X"); ck(VitalBUFIF0('H', 'H'), 'Z', "BUFIF0 en H -> Z");
    ck(VitalBUFIF1('0', '1'), '0', "BUFIF1 d0 en1 (18192-18195)"); ck(VitalBUFIF1('0', '0'), 'Z', "BUFIF1 en0 -> Z");
    ck(VitalBUFIF1('1', 'W'), 'X', "BUFIF1 en W -> X"); ck(VitalBUFIF1('1', 'U'), 'U', "BUFIF1 en U");
    ck(VitalBUFIF1('1', '1', MAPZ), 'H', "BUFIF1 MAPZ 1->H"); ck(VitalBUFIF1('1', '0', MAPZ), 'W', "BUFIF1 MAPZ Z->W");
    ck(VitalINVIF0('1', '0'), '0', "INVIF0 d1 en0 (18213-18216)"); ck(VitalINVIF0('0', 'L'), '1', "INVIF0 d0 enL");
    ck(VitalINVIF0('1', '1'), 'Z', "INVIF0 en1 -> Z"); ck(VitalINVIF0('U', '0'), 'U', "INVIF0 data U -> U");
    ck(VitalINVIF0('Z', '0'), 'X', "INVIF0 data Z -> X");
    ck(VitalINVIF1('1', '1'), '0', "INVIF1 d1 en1 (18222-18225)"); ck(VitalINVIF1('H', 'H'), '0', "INVIF1 dH enH");
    ck(VitalINVIF1('0', '0'), 'Z', "INVIF1 en0 -> Z"); ck(VitalINVIF1('X', '1'), 'X', "INVIF1 data X -> X");
    for a in std_ulogic loop
      ck(VitalBUF(a), To_UX01(a), "BUF " & img(a));
      ck(VitalINV(a), not a, "INV " & img(a));
      ck(VitalINV(a, MAPS), mp(not a, MAPS), "INV/MAPS " & img(a));
      ck(VitalIDENT(a), cvt(a), "IDENT " & img(a));
      for b in std_ulogic loop
        ck(VitalBUFIF0(a, b), o_bufif(b, a, false, '0'), "BUFIF0 d=" & img(a) & " en=" & img(b));
        ck(VitalBUFIF1(a, b), o_bufif(b, a, false, '1'), "BUFIF1 d=" & img(a) & " en=" & img(b));
        ck(VitalINVIF0(a, b), o_bufif(b, a, true, '0'), "INVIF0 d=" & img(a) & " en=" & img(b));
        ck(VitalINVIF1(a, b), o_bufif(b, a, true, '1'), "INVIF1 d=" & img(a) & " en=" & img(b));
        ck(VitalBUFIF1(a, b, MAPZ), mpz(o_bufif(b, a, false, '1'), MAPZ), "BUFIF1/MAPZ d=" & img(a) & " en=" & img(b));
      end loop;
    end loop;
    assert ok report "vital-prim-3: FAIL (" & integer'image(nf) & " mismatches)" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_4 ====
-- IEEE 1076.4-2000 clause 13.4 (VITAL_Primitives package body), logic-primitive FUNCTIONS: VitalMUX2/MUX4/MUX8/VitalMUX, body 20626-20760. Expected values: literal spot checks derived by hand from the body (vital2000.txt line numbers in
-- the comments), plus exhaustive sweeps against oracle functions transcribed from the cited body lines (the oracles use
-- std_logic_1164 operators exactly as the body does). The default ResultMap is the identity on UX01 (declaration
-- ('U','X','0','1')); custom maps check the ResultMap indexing.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_4 is
end entity;

architecture t of e2_audit_vital_4 is
begin
  process
    variable ok : boolean := true;
    variable nf : integer := 0;
    constant IM : string := "UX01ZWLH-";
    constant MAPL : VitalResultMapType := ('U', 'X', 'L', 'H');   -- custom: 0->L, 1->H
    constant MAPS : VitalResultMapType := ('X', 'U', '1', '0');   -- custom: swap
    constant MAPZ : VitalResultZMapType := ('U', 'X', 'L', 'H', 'W');
    constant nullv : std_logic_vector(1 to 0) := (others => '0');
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
          assert false report "vital-prim: " & tag & " got " & img(got) & " expected " & img(exp) severity error;
        end if;
      end if;
    end procedure;
    procedure ckv(got, exp : std_logic_vector; tag : string) is
    begin
      if got'length /= exp'length or imv(got) /= imv(exp) then
        ok := false; nf := nf + 1;
        if nf <= 25 then
          assert false report "vital-prim: " & tag & " got " & imv(got) & " expected " & imv(exp) severity error;
        end if;
      end if;
    end procedure;
    function mp(v : std_ulogic; m : VitalResultMapType) return std_ulogic is
    begin
      return m(v);
    end function;
    function mpz(v : std_ulogic; m : VitalResultZMapType) return std_ulogic is
    begin
      return m(v);
    end function;
    -- oracle: body 18373-18374 cvt_to_ux01z (U X 0 1 Z W L H - -> U X 0 1 Z X 0 1 X)
    function cvt(x : std_ulogic) return std_ulogic is
      constant t : std_logic_vector(0 to 8) := "UX01ZX01X";
    begin
      return t(std_ulogic'pos(x));
    end function;
    -- oracle: body 20247-20253 .. 20303-20309 (n-bit gates fold with and/or/xor, start '1' for AND/NAND else '0')
    function o_fold(d : std_logic_vector; kind : integer) return UX01 is
      variable r : UX01;
    begin
      if kind = 0 or kind = 3 then r := '1'; else r := '0'; end if;
      for i in d'range loop
        if kind = 0 or kind = 3 then r := r and d(i);
        elsif kind = 1 or kind = 4 then r := r or d(i);
        else r := r xor d(i); end if;
      end loop;
      return r;
    end function;
    -- oracle: body 20772-20838 (decoders), 20841-20862 (n-bit decoder: recursive split on the MSB)
    function o_dec(d : std_logic_vector; en : std_ulogic; m : VitalResultMapType) return std_logic_vector is
      constant dm : integer := d'length - 1;
      variable a : std_logic_vector(dm downto 0) := d;
      variable r2 : std_logic_vector(1 downto 0);
      variable r4 : std_logic_vector(3 downto 0);
      variable r8 : std_logic_vector(7 downto 0);
    begin
      if d'length = 1 then
        r2(1) := m(en and a(0)); r2(0) := m(en and (not a(0))); return r2;
      elsif d'length = 2 then
        r4(3) := m(en and a(1) and a(0)); r4(2) := m(en and a(1) and (not a(0)));
        r4(1) := m(en and (not a(1)) and a(0)); r4(0) := m(en and (not a(1)) and (not a(0))); return r4;
      elsif d'length = 3 then
        r8(7) := a(2) and a(1) and a(0);       r8(6) := a(2) and a(1) and (not a(0));
        r8(5) := a(2) and (not a(1)) and a(0); r8(4) := a(2) and (not a(1)) and (not a(0));
        r8(3) := (not a(2)) and a(1) and a(0); r8(2) := (not a(2)) and a(1) and (not a(0));
        r8(1) := (not a(2)) and (not a(1)) and a(0); r8(0) := (not a(2)) and (not a(1)) and (not a(0));
        for k in 0 to 7 loop r8(k) := m(en and r8(k)); end loop;
        return r8;
      else
        return o_dec(a(dm - 1 downto 0), en and a(dm), m) & o_dec(a(dm - 1 downto 0), en and (not a(dm)), m);
      end if;
    end function;
    -- oracle: body 20626-20639 / VitalSame 19254-19262
    function o_same(a, b : std_ulogic) return std_ulogic is
    begin
      if To_UX01(a) = To_UX01(b) then return To_UX01(a); else return 'X'; end if;
    end function;
    function o_mux2(d1, d0, s : std_ulogic) return std_ulogic is
    begin
      case To_X01(s) is
        when '0' => return To_UX01(d0);
        when '1' => return To_UX01(d1);
        when others => return o_same(d1, d0);
      end case;
    end function;
    function o_mux4(d : std_logic_vector(3 downto 0); s : std_logic_vector(1 downto 0)) return std_ulogic is
      variable sl : std_logic_vector(1 downto 0) := To_X01(s);
    begin
      case sl is
        when "00" => return To_UX01(d(0));
        when "01" => return To_UX01(d(1));
        when "10" => return To_UX01(d(2));
        when "11" => return To_UX01(d(3));
        when "0X" => return o_same(d(1), d(0));
        when "1X" => return o_same(d(2), d(3));
        when "X0" => return o_same(d(2), d(0));
        when "X1" => return o_same(d(3), d(1));
        when others => return o_same(o_same(d(3), d(2)), o_same(d(1), d(0)));
      end case;
    end function;
    function o_mux8(d : std_logic_vector(7 downto 0); s : std_logic_vector(2 downto 0)) return std_ulogic is
    begin
      case To_X01(s(2)) is
        when '0' => return o_mux4(d(3 downto 0), s(1 downto 0));
        when '1' => return o_mux4(d(7 downto 4), s(1 downto 0));
        when others => return o_same(o_mux4(d(3 downto 0), s(1 downto 0)), o_mux4(d(7 downto 4), s(1 downto 0)));
      end case;
    end function;
    -- oracle: body 20688-20735 (VInterMux) on 1-based descending aliases. For more than two select bits the recursion
    -- splits on sel(MSB) (X selects both halves and VitalSame's them) down to 4-element MUX4 groups on sel(2 downto 1);
    -- it is evaluated bottom-up here (the same nesting): group results, then one combine level per select bit 3..n.
    function o_inter(d : std_logic_vector; s : std_logic_vector) return std_ulogic is
      constant n : integer := s'length;
      variable da : std_logic_vector(d'length downto 1) := d;
      variable sa : std_logic_vector(n downto 1) := s;
      variable g : std_logic_vector(0 to 2 ** n);
      variable cnt : integer;
      variable q4 : std_logic_vector(3 downto 0);
      variable q2 : std_logic_vector(1 downto 0);
      variable lo, hi : std_ulogic;
    begin
      if n = 1 then return o_mux2(da(2), da(1), sa(1));
      elsif n = 2 then
        q4 := da(4) & da(3) & da(2) & da(1); q2 := sa(2) & sa(1);
        return o_mux4(q4, q2);
      elsif n > 2 then
        cnt := 2 ** (n - 2);
        q2 := sa(2) & sa(1);
        for j in 0 to cnt - 1 loop
          q4 := da(4 * j + 4) & da(4 * j + 3) & da(4 * j + 2) & da(4 * j + 1);
          g(j) := o_mux4(q4, q2);
        end loop;
        for b in 3 to n loop
          cnt := cnt / 2;
          for j in 0 to cnt - 1 loop
            lo := g(2 * j); hi := g(2 * j + 1);
            case To_X01(sa(b)) is
              when '0' => g(j) := lo;
              when '1' => g(j) := hi;
              when others => g(j) := o_same(lo, hi);
            end case;
          end loop;
        end loop;
        return g(0);
      else return 'X';
      end if;
    end function;
    -- oracle: body 20744-20760 (VitalMUX: pad to 2**sel elements with 'X', or take the low 2**sel elements)
    function o_mux(d : std_logic_vector; s : std_logic_vector) return std_ulogic is
      constant msb : integer := 2 ** s'length;
      variable da : std_logic_vector(d'length downto 1) := d;
      variable sa : std_logic_vector(s'length downto 1) := s;
      variable l : std_logic_vector(msb downto 1) := (others => 'X');
    begin
      if d'length <= msb then
        for i in d'length downto 1 loop l(i) := da(i); end loop;
      else
        for i in msb downto 1 loop l(i) := da(i); end loop;
      end if;
      return o_inter(l, sa);
    end function;
    -- oracle: body 18180-18227 (BufIf/InvIf tables, enable row / data column); lvl = the active enable level
    function o_bufif(en, d : std_ulogic; inv : boolean; lvl : std_ulogic) return std_ulogic is
      variable v : std_ulogic;
    begin
      if en = 'U' then return 'U'; end if;
      if (lvl = '0' and (en = '1' or en = 'H')) or (lvl = '1' and (en = '0' or en = 'L')) then return 'Z'; end if;
      if (lvl = '0' and (en = '0' or en = 'L')) or (lvl = '1' and (en = '1' or en = 'H')) then
        if d = '1' or d = 'H' then v := '1';
        elsif d = '0' or d = 'L' then v := '0';
        elsif d = 'U' then return 'U';
        else return 'X'; end if;
        if inv then
          if v = '1' then return '0'; else return '1'; end if;
        end if;
        return v;
      end if;
      return 'X';
    end function;
    variable v1 : std_logic_vector(0 downto 0);
    variable v2 : std_logic_vector(1 downto 0);
    variable v3 : std_logic_vector(2 downto 0);
    variable v4 : std_logic_vector(3 downto 0);
    variable v5 : std_logic_vector(4 downto 0);
    variable v8 : std_logic_vector(7 downto 0);
    variable q : integer;
  begin
    -- ---- multiplexers (body 20626-20760) ----
    ck(VitalMUX2('1', '0', '0'), '0', "MUX2 sel0 -> Data0 (20635)");
    ck(VitalMUX2('1', '0', '1'), '1', "MUX2 sel1 -> Data1 (20636)");
    ck(VitalMUX2('1', '0', 'X'), 'X', "MUX2 selX differing -> X (VitalSame)");
    ck(VitalMUX2('1', '1', 'X'), '1', "MUX2 selX equal -> 1");
    ck(VitalMUX2('H', '1', 'Z'), '1', "MUX2 selZ H,1 -> 1 (To_X01(Z)=X, VitalSame via To_UX01)");
    ck(VitalMUX2('U', 'U', 'U'), 'U', "MUX2 selU U,U -> U");
    ck(VitalMUX2('U', '1', 'U'), 'X', "MUX2 selU U,1 -> X");
    ck(VitalMUX2('1', '0', 'L'), '0', "MUX2 selL -> Data0"); ck(VitalMUX2('1', '0', 'H'), '1', "MUX2 selH -> Data1");
    ck(VitalMUX2('Z', '0', '1'), 'X', "MUX2 data Z -> To_UX01 = X");
    ck(VitalMUX2('1', '0', '1', MAPL), 'H', "MUX2 MAPL");
    for a in std_ulogic loop for b in std_ulogic loop for c in std_ulogic loop
      ck(VitalMUX2(a, b, c), o_mux2(a, b, c), "MUX2 " & img(a) & img(b) & img(c));
      ck(VitalMUX2(a, b, c, MAPS), mp(o_mux2(a, b, c), MAPS), "MUX2/MAPS " & img(a) & img(b) & img(c));
    end loop; end loop; end loop;
    -- MUX4: Data(3..0) = "1100": D3=1 D2=1 D1=0 D0=0 (20653-20662)
    v4 := "1100";
    ck(VitalMUX4(v4, "00"), '0', "MUX4 00 -> D0"); ck(VitalMUX4(v4, "01"), '0', "MUX4 01 -> D1");
    ck(VitalMUX4(v4, "10"), '1', "MUX4 10 -> D2"); ck(VitalMUX4(v4, "11"), '1', "MUX4 11 -> D3");
    ck(VitalMUX4(v4, "0X"), '0', "MUX4 0X -> same(D1,D0)=0"); ck(VitalMUX4(v4, "1X"), '1', "MUX4 1X -> same(D2,D3)=1");
    ck(VitalMUX4(v4, "X0"), 'X', "MUX4 X0 -> same(D2,D0)=X"); ck(VitalMUX4(v4, "X1"), 'X', "MUX4 X1 -> same(D3,D1)=X");
    ck(VitalMUX4(v4, "XX"), 'X', "MUX4 XX -> same(same(1,1),same(0,0)) = same(1,0) = X");
    ck(VitalMUX4(v4, "1U"), '1', "MUX4 1U ~ 1X (To_X01(U)=X)"); ck(VitalMUX4(v4, "ZZ"), 'X', "MUX4 ZZ -> OTHERS");
    ck(VitalMUX4(v4, "HL"), '1', "MUX4 HL ~ 10 -> D2");
    ck(VitalMUX4("1111", "XX"), '1', "MUX4 XX all ones -> 1"); ck(VitalMUX4("HHHH", "XU"), '1', "MUX4 HHHH -> 1 via To_UX01");
    ck(VitalMUX4(v4, "00", MAPL), 'L', "MUX4 MAPL");
    for i in 0 to 255 loop
      for k in 0 to 3 loop
        q := (i / (4 ** k)) mod 4;
        if q = 0 then v4(k) := '0'; elsif q = 1 then v4(k) := '1'; elsif q = 2 then v4(k) := 'X'; else v4(k) := 'H'; end if;
      end loop;
      for a in std_ulogic loop for b in std_ulogic loop
        v2 := a & b;
        ck(VitalMUX4(v4, v2), o_mux4(v4, v2), "MUX4 d=" & imv(v4) & " s=" & imv(v2));
      end loop; end loop;
    end loop;
    -- MUX8: Data(7..0) = "10110100" (20675-20685)
    v8 := "10110100";
    ck(VitalMUX8(v8, "000"), '0', "MUX8 000 -> D0"); ck(VitalMUX8(v8, "010"), '1', "MUX8 010 -> D2=1");
    ck(VitalMUX8(v8, "101"), '1', "MUX8 101 -> D5=1"); ck(VitalMUX8(v8, "111"), '1', "MUX8 111 -> D7=1");
    ck(VitalMUX8(v8, "011"), '0', "MUX8 011 -> D3=0"); ck(VitalMUX8(v8, "110"), '0', "MUX8 110 -> D6=0");
    ck(VitalMUX8(v8, "X00"), 'X', "MUX8 X00: same(MUX4(D3..0,00)=D0=0, MUX4(D7..4,00)=D4=1) = X");
    ck(VitalMUX8("11110000", "X00"), 'X', "MUX8 X00 differing halves");
    ck(VitalMUX8("11111111", "XXX"), '1', "MUX8 XXX all ones -> 1");
    ck(VitalMUX8("00110011", "X11"), '0', "MUX8 X11: D3=0 vs D7=0 -> same = 0");
    for i in 0 to 255 loop
      for k in 0 to 7 loop
        q := ((i * 37 + 11) / (3 ** (k mod 5))) mod 3;
        if q = 0 then v8(k) := '0'; elsif q = 1 then v8(k) := '1'; else v8(k) := 'X'; end if;
      end loop;
      for a in std_ulogic loop for b in std_ulogic loop for c in std_ulogic loop
        v3 := a & b & c;
        if i mod 8 = 0 or ((a = '0' or a = '1' or a = 'X') and (b = '0' or b = '1' or b = 'X') and (c = '0' or c = '1' or c = 'X')) then
          ck(VitalMUX8(v8, v3), o_mux8(v8, v3), "MUX8 d=" & imv(v8) & " s=" & imv(v3));
        end if;
      end loop; end loop; end loop;
    end loop;
    -- VitalMUX general (body 20738-20760): select value k picks the k-th element counted from the right (0-based)
    v8 := "00100000";
    ck(VitalMUX(v8, "101"), '1', "MUX 101 one-hot at 5th (20712-20723)");
    ck(VitalMUX(v8, "100"), '0', "MUX 100"); ck(VitalMUX(v8, "111"), '0', "MUX 111");
    ck(VitalMUX("10", "1"), '1', "MUX 1-bit select high"); ck(VitalMUX("10", "0"), '0', "MUX 1-bit select low");
    ck(VitalMUX("10", "X"), 'X', "MUX 1-bit select X");
    ck(VitalMUX("1101", "01"), '0', "MUX 2-bit sel 01 -> second from right = 0"); ck(VitalMUX("1101", "10"), '1', "MUX 2-bit sel 10");
    ck(VitalMUX("110", "11"), 'X', "MUX short data: lDat(4)='X' (20747) -> X"); ck(VitalMUX("110", "10"), '1', "MUX short data sel 10 -> 1");
    ck(VitalMUX("110", "00"), '0', "MUX short data sel 00");
    ck(VitalMUX("00000001", "000", MAPL), 'H', "MUX MAPL");
    ck(VitalMUX("0000000000000000", "0000"), '0', "MUX 4-bit select all zeros");
    ck(VitalMUX("1000000000000000", "1111"), '1', "MUX 4-bit select 15 (top)");
    ck(VitalMUX("0100000000000000", "1X11"), '0', "MUX 1X11 -> both candidates 0");
    ck(VitalMUX("0100000000000000", "X110"), 'X', "MUX X110 -> same(alias(7)=0, alias(15)=1)");
    for i in 0 to 255 loop
      for k in 0 to 7 loop
        q := ((i * 29 + 5) / (3 ** (k mod 5))) mod 3;
        if q = 0 then v8(k) := '0'; elsif q = 1 then v8(k) := '1'; else v8(k) := 'X'; end if;
      end loop;
      v5 := v8(4 downto 0);
      for a in std_ulogic loop for b in std_ulogic loop for c in std_ulogic loop
        v3 := a & b & c;
        if i mod 16 = 0 or ((a = '0' or a = '1' or a = 'X') and (b = '0' or b = '1' or b = 'X') and (c = '0' or c = '1' or c = 'X')) then
          ck(VitalMUX(v8, v3), o_mux(v8, v3), "MUX8/3 d=" & imv(v8) & " s=" & imv(v3));
          ck(VitalMUX(v5, v3), o_mux(v5, v3), "MUX5/3 d=" & imv(v5) & " s=" & imv(v3));
        end if;
      end loop; end loop; end loop;
    end loop;
    assert ok report "vital-prim-4: FAIL (" & integer'image(nf) & " mismatches)" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_5 ====
-- IEEE 1076.4-2000 clause 13.4 (VITAL_Primitives package body), logic-primitive FUNCTIONS: VitalDECODER2/4/8/VitalDECODER, body 20772-20862. Expected values: literal spot checks derived by hand from the body (vital2000.txt line numbers in
-- the comments), plus exhaustive sweeps against oracle functions transcribed from the cited body lines (the oracles use
-- std_logic_1164 operators exactly as the body does). The default ResultMap is the identity on UX01 (declaration
-- ('U','X','0','1')); custom maps check the ResultMap indexing.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_5 is
end entity;

architecture t of e2_audit_vital_5 is
begin
  process
    variable ok : boolean := true;
    variable nf : integer := 0;
    constant IM : string := "UX01ZWLH-";
    constant MAPL : VitalResultMapType := ('U', 'X', 'L', 'H');   -- custom: 0->L, 1->H
    constant MAPS : VitalResultMapType := ('X', 'U', '1', '0');   -- custom: swap
    constant MAPZ : VitalResultZMapType := ('U', 'X', 'L', 'H', 'W');
    constant nullv : std_logic_vector(1 to 0) := (others => '0');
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
          assert false report "vital-prim: " & tag & " got " & img(got) & " expected " & img(exp) severity error;
        end if;
      end if;
    end procedure;
    procedure ckv(got, exp : std_logic_vector; tag : string) is
    begin
      if got'length /= exp'length or imv(got) /= imv(exp) then
        ok := false; nf := nf + 1;
        if nf <= 25 then
          assert false report "vital-prim: " & tag & " got " & imv(got) & " expected " & imv(exp) severity error;
        end if;
      end if;
    end procedure;
    function mp(v : std_ulogic; m : VitalResultMapType) return std_ulogic is
    begin
      return m(v);
    end function;
    function mpz(v : std_ulogic; m : VitalResultZMapType) return std_ulogic is
    begin
      return m(v);
    end function;
    -- oracle: body 18373-18374 cvt_to_ux01z (U X 0 1 Z W L H - -> U X 0 1 Z X 0 1 X)
    function cvt(x : std_ulogic) return std_ulogic is
      constant t : std_logic_vector(0 to 8) := "UX01ZX01X";
    begin
      return t(std_ulogic'pos(x));
    end function;
    -- oracle: body 20247-20253 .. 20303-20309 (n-bit gates fold with and/or/xor, start '1' for AND/NAND else '0')
    function o_fold(d : std_logic_vector; kind : integer) return UX01 is
      variable r : UX01;
    begin
      if kind = 0 or kind = 3 then r := '1'; else r := '0'; end if;
      for i in d'range loop
        if kind = 0 or kind = 3 then r := r and d(i);
        elsif kind = 1 or kind = 4 then r := r or d(i);
        else r := r xor d(i); end if;
      end loop;
      return r;
    end function;
    -- oracle: body 20772-20838 (decoders), 20841-20862 (n-bit decoder: recursive split on the MSB)
    function o_dec(d : std_logic_vector; en : std_ulogic; m : VitalResultMapType) return std_logic_vector is
      constant dm : integer := d'length - 1;
      variable a : std_logic_vector(dm downto 0) := d;
      variable r2 : std_logic_vector(1 downto 0);
      variable r4 : std_logic_vector(3 downto 0);
      variable r8 : std_logic_vector(7 downto 0);
      variable big : std_logic_vector(2 ** d'length - 1 downto 0);
      variable t : std_ulogic;
    begin
      if d'length = 1 then
        r2(1) := m(en and a(0)); r2(0) := m(en and (not a(0))); return r2;
      elsif d'length = 2 then
        r4(3) := m(en and a(1) and a(0)); r4(2) := m(en and a(1) and (not a(0)));
        r4(1) := m(en and (not a(1)) and a(0)); r4(0) := m(en and (not a(1)) and (not a(0))); return r4;
      elsif d'length = 3 then
        r8(7) := a(2) and a(1) and a(0);       r8(6) := a(2) and a(1) and (not a(0));
        r8(5) := a(2) and (not a(1)) and a(0); r8(4) := a(2) and (not a(1)) and (not a(0));
        r8(3) := (not a(2)) and a(1) and a(0); r8(2) := (not a(2)) and a(1) and (not a(0));
        r8(1) := (not a(2)) and (not a(1)) and a(0); r8(0) := (not a(2)) and (not a(1)) and (not a(0));
        for k in 0 to 7 loop r8(k) := m(en and r8(k)); end loop;
        return r8;
      else
        -- n > 3 (20857-20861): the recursion ANDs Enable with Data(msb) (upper half) or NOT Data(msb) (lower half)
        -- down to the 2/4/8 leaves; AND on UX01 is associative, so output index k = map(en AND the product of
        -- (Data(i) if bit i of k else NOT Data(i)))
        for k in 0 to 2 ** d'length - 1 loop
          t := en;
          for i in 0 to dm loop
            if (k / (2 ** i)) mod 2 = 1 then t := t and a(i); else t := t and (not a(i)); end if;
          end loop;
          big(k) := m(t);
        end loop;
        return big;
      end if;
    end function;
    -- oracle: body 20626-20639 / VitalSame 19254-19262
    function o_same(a, b : std_ulogic) return std_ulogic is
    begin
      if To_UX01(a) = To_UX01(b) then return To_UX01(a); else return 'X'; end if;
    end function;
    function o_mux2(d1, d0, s : std_ulogic) return std_ulogic is
    begin
      case To_X01(s) is
        when '0' => return To_UX01(d0);
        when '1' => return To_UX01(d1);
        when others => return o_same(d1, d0);
      end case;
    end function;
    function o_mux4(d : std_logic_vector(3 downto 0); s : std_logic_vector(1 downto 0)) return std_ulogic is
      variable sl : std_logic_vector(1 downto 0) := To_X01(s);
    begin
      case sl is
        when "00" => return To_UX01(d(0));
        when "01" => return To_UX01(d(1));
        when "10" => return To_UX01(d(2));
        when "11" => return To_UX01(d(3));
        when "0X" => return o_same(d(1), d(0));
        when "1X" => return o_same(d(2), d(3));
        when "X0" => return o_same(d(2), d(0));
        when "X1" => return o_same(d(3), d(1));
        when others => return o_same(o_same(d(3), d(2)), o_same(d(1), d(0)));
      end case;
    end function;
    function o_mux8(d : std_logic_vector(7 downto 0); s : std_logic_vector(2 downto 0)) return std_ulogic is
    begin
      case To_X01(s(2)) is
        when '0' => return o_mux4(d(3 downto 0), s(1 downto 0));
        when '1' => return o_mux4(d(7 downto 4), s(1 downto 0));
        when others => return o_same(o_mux4(d(3 downto 0), s(1 downto 0)), o_mux4(d(7 downto 4), s(1 downto 0)));
      end case;
    end function;
    -- oracle: body 20688-20735 (VInterMux) on 1-based descending aliases
    function o_inter(d : std_logic_vector; s : std_logic_vector) return std_ulogic is
      constant sm : integer := s'length;
      constant dh : integer := d'length;
      constant dl : integer := d'length / 2;
      variable da : std_logic_vector(d'length downto 1) := d;
      variable sa : std_logic_vector(s'length downto 1) := s;
    begin
      if s'length = 1 then return o_mux2(da(2), da(1), sa(1));
      elsif s'length = 2 then return o_mux4(da, sa);
      elsif s'length > 2 then
        case To_X01(sa(sm)) is
          when '0' => return o_inter(da(dl downto 1), sa(sm - 1 downto 1));
          when '1' => return o_inter(da(dh downto dl + 1), sa(sm - 1 downto 1));
          when others => return o_same(o_inter(da(dl downto 1), sa(sm - 1 downto 1)),
                                       o_inter(da(dh downto dl + 1), sa(sm - 1 downto 1)));
        end case;
      else return 'X';
      end if;
    end function;
    -- oracle: body 20744-20760 (VitalMUX: pad to 2**sel elements with 'X', or take the low 2**sel elements)
    function o_mux(d : std_logic_vector; s : std_logic_vector) return std_ulogic is
      constant msb : integer := 2 ** s'length;
      variable da : std_logic_vector(d'length downto 1) := d;
      variable sa : std_logic_vector(s'length downto 1) := s;
      variable l : std_logic_vector(msb downto 1) := (others => 'X');
    begin
      if d'length <= msb then
        for i in d'length downto 1 loop l(i) := da(i); end loop;
      else
        for i in msb downto 1 loop l(i) := da(i); end loop;
      end if;
      return o_inter(l, sa);
    end function;
    -- oracle: body 18180-18227 (BufIf/InvIf tables, enable row / data column); lvl = the active enable level
    function o_bufif(en, d : std_ulogic; inv : boolean; lvl : std_ulogic) return std_ulogic is
      variable v : std_ulogic;
    begin
      if en = 'U' then return 'U'; end if;
      if (lvl = '0' and (en = '1' or en = 'H')) or (lvl = '1' and (en = '0' or en = 'L')) then return 'Z'; end if;
      if (lvl = '0' and (en = '0' or en = 'L')) or (lvl = '1' and (en = '1' or en = 'H')) then
        if d = '1' or d = 'H' then v := '1';
        elsif d = '0' or d = 'L' then v := '0';
        elsif d = 'U' then return 'U';
        else return 'X'; end if;
        if inv then
          if v = '1' then return '0'; else return '1'; end if;
        end if;
        return v;
      end if;
      return 'X';
    end function;
    variable v1 : std_logic_vector(0 downto 0);
    variable v2 : std_logic_vector(1 downto 0);
    variable v3 : std_logic_vector(2 downto 0);
    variable v4 : std_logic_vector(3 downto 0);
    variable v5 : std_logic_vector(4 downto 0);
    variable v8 : std_logic_vector(7 downto 0);
    variable r8 : std_logic_vector(7 downto 0);
    variable r2 : std_logic_vector(1 downto 0);
    variable r4 : std_logic_vector(3 downto 0);
    variable q : integer;
    variable r16 : std_logic_vector(15 downto 0);
    variable r32 : std_logic_vector(31 downto 0);
  begin
    -- ---- decoders (body 20772-20862) ----
    -- literal cases; each result is first assigned to a constrained variable (a native decoder result used directly
    -- as the actual of an unconstrained formal is rejected by e1b2, see e2_audit_vital_6)
    r2 := VitalDECODER2('1', '1'); ckv(r2, "10", "DECODER2 d1 en1");
    r2 := VitalDECODER2('0', '1'); ckv(r2, "01", "DECODER2 d0 en1");
    r2 := VitalDECODER2('1', '0'); ckv(r2, "00", "DECODER2 en0");
    r2 := VitalDECODER2('1', 'X'); ckv(r2, "X0", "DECODER2 enX d1: (X and 1 = X, X and 0 = 0)");
    r2 := VitalDECODER2('0', 'U'); ckv(r2, "0U", "DECODER2 enU d0: (U and 0 = 0, U and 1 = U)");
    r2 := VitalDECODER2('1', '1', MAPL); ckv(r2, "HL", "DECODER2 MAPL");
    r4 := VitalDECODER4("10", '1'); ckv(r4, "0100", "DECODER4 10");
    r4 := VitalDECODER4("00", '1'); ckv(r4, "0001", "DECODER4 00");
    r4 := VitalDECODER4("11", '1'); ckv(r4, "1000", "DECODER4 11");
    r4 := VitalDECODER4("11", '0'); ckv(r4, "0000", "DECODER4 en0");
    r4 := VitalDECODER4("1X", '1'); ckv(r4, "XX00", "DECODER4 1X: r3=1&1&X=X r2=1&1&nX=X r1=0 r0=0");
    r8 := VitalDECODER8("101", '1'); ckv(r8, "00100000", "DECODER8 101 (20820-20836)");
    r8 := VitalDECODER8("000", '1'); ckv(r8, "00000001", "DECODER8 000");
    r8 := VitalDECODER8("111", '1'); ckv(r8, "10000000", "DECODER8 111");
    r8 := VitalDECODER8("101", 'X'); ckv(r8, "00X00000", "DECODER8 enX: only the matching row is X");
    r2 := VitalDECODER("1", '1'); ckv(r2, "10", "DECODER n=1 -> DECODER2");
    r4 := VitalDECODER("01", '1'); ckv(r4, "0010", "DECODER n=2");
    r8 := VitalDECODER("101", '1'); ckv(r8, "00100000", "DECODER n=3");
    r16 := VitalDECODER("1010", '1'); ckv(r16, "0000010000000000", "DECODER n=4: 10 -> index 10 of 16 (20857-20861)");
    r16 := VitalDECODER("0000", '1'); ckv(r16, "0000000000000001", "DECODER n=4 zero");
    r16 := VitalDECODER("1111", '1'); ckv(r16, "1000000000000000", "DECODER n=4 top");
    r16 := VitalDECODER("1111", '0'); ckv(r16, "0000000000000000", "DECODER n=4 en0");
    r32 := VitalDECODER("11111", '1'); ckv(r32, "10000000000000000000000000000000", "DECODER n=5 top");
    for e in std_ulogic loop
      for a in std_ulogic loop
        v1(0) := a;
        r2 := VitalDECODER2(a, e);
        ckv(r2, o_dec(v1, e, VitalDefaultResultMap), "DECODER2 en=" & img(e) & " d=" & img(a));
        r2 := VitalDECODER2(a, e, MAPL);
        ckv(r2, o_dec(v1, e, MAPL), "DECODER2/MAPL en=" & img(e) & " d=" & img(a));
        for b in std_ulogic loop
          v2 := a & b;
          r4 := VitalDECODER4(v2, e);
          ckv(r4, o_dec(v2, e, VitalDefaultResultMap), "DECODER4 en=" & img(e) & " d=" & imv(v2));
          r4 := VitalDECODER4(v2, e, MAPS);
          ckv(r4, o_dec(v2, e, MAPS), "DECODER4/MAPS en=" & img(e) & " d=" & imv(v2));
          for c in std_ulogic loop
            v3 := a & b & c;
            r8 := VitalDECODER8(v3, e);
            ckv(r8, o_dec(v3, e, VitalDefaultResultMap), "DECODER8 en=" & img(e) & " d=" & imv(v3));
            r8 := VitalDECODER(v3, e);
            ckv(r8, o_dec(v3, e, VitalDefaultResultMap), "DECODER3 en=" & img(e) & " d=" & imv(v3));
          end loop;
        end loop;
      end loop;
      for i in 0 to 255 loop
        for k in 0 to 3 loop
          q := (i / (4 ** k)) mod 4;
          if q = 0 then v4(k) := '0'; elsif q = 1 then v4(k) := '1'; elsif q = 2 then v4(k) := 'X'; else v4(k) := 'U'; end if;
        end loop;
        r16 := VitalDECODER(v4, e);
        ckv(r16, o_dec(v4, e, VitalDefaultResultMap), "DECODER4n en=" & img(e) & " d=" & imv(v4));
        r16 := VitalDECODER(v4, e, MAPL);
        ckv(r16, o_dec(v4, e, MAPL), "DECODER4n/MAPL en=" & img(e) & " d=" & imv(v4));
        v5 := v4 & v4(i mod 4);
        r32 := VitalDECODER(v5, e);
        ckv(r32, o_dec(v5, e, VitalDefaultResultMap), "DECODER5n en=" & img(e) & " d=" & imv(v5));
      end loop;
    end loop;
    assert ok report "vital-prim-5: FAIL (" & integer'image(nf) & " mismatches)" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_6 ====
-- IEEE 1076.4-2000 clause 13.4: VitalIDENT with an explicit ResultMap (body 20563-20569:
-- RETURN ResultMap(To_UX01Z(Data)); To_UX01Z is the cvt_to_ux01z table 18373-18374, 'U','X','0','1','Z','X','0','1','X'
-- for U X 0 1 Z W L H -). VitalResultZMapType is array (UX01Z) of std_ulogic, five elements.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_6 is
end entity;

architecture t of e2_audit_vital_6 is
begin
  process
    variable ok : boolean := true;
    constant MAPZ : VitalResultZMapType := ('U', 'X', 'L', 'H', 'W');
    constant IM : string := "UX01ZWLH-";
    constant EXP : string := "UXLHWXLHX";   -- body 18374 then MAPZ: U->U, X->X, 0->L, 1->H, Z->W, W->X, L->L, H->H, -->X
    variable r : std_ulogic;
  begin
    for a in std_ulogic loop
      r := VitalIDENT(a, MAPZ);
      if std_ulogic'image(r)(2) /= EXP(std_ulogic'pos(a) + 1) then
        ok := false;
        assert false report "vital-ident: map(" & IM(std_ulogic'pos(a) + 1 to std_ulogic'pos(a) + 1) & ") got "
          & std_ulogic'image(r) & " expected " & EXP(std_ulogic'pos(a) + 1 to std_ulogic'pos(a) + 1) severity error;
      end if;
    end loop;
    assert ok report "vital-ident: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_7 ====
-- IEEE 1076.4-2000 clause 13.4: VitalMUX with Data longer than 2**dSelect'length (body 20744-20760: msb = 2**length,
-- the last branch copies DataAlias(msb downto 1), i.e. the msb rightmost elements; the leftmost excess elements are
-- ignored). Select value k picks the k-th element from the right.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_7 is
end entity;

architecture t of e2_audit_vital_7 is
begin
  process
    variable ok : boolean := true;
    variable r : std_ulogic;
    variable d8 : std_logic_vector(7 downto 0) := "00010000";
  begin
    r := VitalMUX("100000000", "000");   -- 9 data elements, 3 select bits: only the low 8 elements: element 0 = '0'
    assert r = '0' report "vital-mux-long: 9 elements sel 000 got " & std_ulogic'image(r) & " expected '0'" severity error;
    ok := ok and r = '0';
    r := VitalMUX(d8, "00");             -- 8 elements, 2 select bits: the low 4 elements "0000" -> '0'
    assert r = '0' report "vital-mux-long: 8 elements sel 00 got " & std_ulogic'image(r) severity error;
    ok := ok and r = '0';
    r := VitalMUX("110000", "11");       -- 6 elements, 2 select bits: low 4 elements "0000" ; sel 11 -> element 3 = '0'
    assert r = '0' report "vital-mux-long: 6 elements sel 11 got " & std_ulogic'image(r) severity error;
    ok := ok and r = '0';
    r := VitalMUX("011111", "11");       -- low 4 elements "1111"; sel 11 -> '1'
    assert r = '1' report "vital-mux-long: 6 elements sel 11 got " & std_ulogic'image(r) & " expected '1'" severity error;
    ok := ok and r = '1';
    assert ok report "vital-mux-long: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_8 ====
-- IEEE 1076.4-2000 clause 13.4: the function results of VitalDECODER2/4/8/VitalDECODER (body 20772-20862) are ordinary
-- std_logic_vector values (declared return types std_logic_vector2/4/8 and std_logic_vector), usable as the actual of a
-- formal of unconstrained type std_logic_vector. VitalDECODER of a null Data returns "X" (20862).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_8 is
end entity;

architecture t of e2_audit_vital_8 is
begin
  process
    variable ok : boolean := true;
    constant nullv : std_logic_vector(1 to 0) := (others => '0');
    variable v3 : std_logic_vector(2 downto 0) := "101";
    function len(x : std_logic_vector) return integer is begin return x'length; end function;
  begin
    ok := ok and len(VitalDECODER2('1', '1')) = 2;         -- 20777: returns std_logic_vector2
    assert len(VitalDECODER2('1', '1')) = 2 report "vital-decoder: DECODER2 length" severity error;
    ok := ok and len(VitalDECODER4("10", '1')) = 4;
    assert len(VitalDECODER4("10", '1')) = 4 report "vital-decoder: DECODER4 length" severity error;
    ok := ok and len(VitalDECODER8(v3, '1')) = 8;
    assert len(VitalDECODER8(v3, '1')) = 8 report "vital-decoder: DECODER8 length" severity error;
    ok := ok and len(VitalDECODER(v3, '1')) = 8;           -- 20855-20856: length 3 -> DECODER8
    assert len(VitalDECODER(v3, '1')) = 8 report "vital-decoder: DECODER length 3" severity error;
    ok := ok and len(VitalDECODER(nullv, '1')) = 1;        -- 20862: ELSE RETURN "X"
    assert len(VitalDECODER(nullv, '1')) = 1 report "vital-decoder: DECODER null data length" severity error;
    assert ok report "vital-decoder: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_9 ====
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


-- ==== bf_vhdl_wait_until_call_timeout ====
-- IEEE 1076-2008 10.2: a wait whose condition calls a function keeps the deadline its timeout clause set, however
-- often the condition is evaluated.
entity bf_vhdl_wait_until_call_timeout is
end entity;

architecture sim of bf_vhdl_wait_until_call_timeout is
  signal n : integer := 0;
  function above(x, limit : integer) return boolean is
    variable result : boolean;
  begin
    if x > limit then
      result := true;
    else
      result := false;
    end if;
    return result;
  end function;
begin
  n <= n + 1 after 10 ns when n < 8;
  process
    variable start : time;
  begin
    wait until above(n, 100) for 37 ns;
    assert now = 37 ns report "first timeout" severity failure;
    wait until above(n, 100) for 5 ns;
    assert now = 42 ns report "second timeout" severity failure;
    wait until above(n, 4) for 30 ns;
    assert now = 50 ns and n = 5 report "condition" severity failure;
    -- The deadline of the wait before, 72 ns, is over.
    wait for 40 ns;
    assert now = 90 ns report "stale deadline" severity failure;
    for i in 1 to 3 loop
      start := now;
      wait until above(n, 100) for 7 ns;
      assert now = start + 7 ns report "loop" severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_wait_on_stored_names_20261128 ====
-- IEEE 1076-2019 10.2, 6.6.2, 15.4.3: the sensitivity list of a wait
-- statement names signals by the declarations its names denote. The
-- extended identifier \S\ is not the basic identifier s (15.4.3): `wait on
-- \S\` resumes only on events on \S\. An alias of an element of a signal
-- denotes that element (6.6.2): `wait on av` resumes only on events on
-- v(2), not on another element of v. fsim used to look these names up by
-- their spelling (wakes 2 and 2). Vivado xsim 2025.2.1 gives the counts
-- checked below.
entity vhdl_wait_on_stored_names_20261128 is
end entity;
architecture sim of vhdl_wait_on_stored_names_20261128 is
  type rec_t is record
    f : integer;
    \F\ : integer;
  end record;
  signal r : rec_t := (0, 0);
  signal \S\ : integer := 0;
  signal s : integer := 0;
  signal v : bit_vector(0 to 3) := "0000";
  alias av : bit is v(2);
  alias whole : integer is s;
  signal wakes_f, wakes_xf, wakes_xs, wakes_s, wakes_v, wakes_av,
    wakes_alias, wakes_p : integer := 0;
  procedure waiter (signal p : in integer; signal n : out integer;
    count : integer) is
  begin
    for i in 1 to count loop
      wait on p;
      n <= i;
    end loop;
  end procedure;
begin
  stim : process
  begin
    wait for 1 ns; r.f <= 1;
    wait for 1 ns; r.\F\ <= 1;
    wait for 1 ns; \S\ <= 1;
    wait for 1 ns; s <= 1;
    wait for 1 ns; v(0) <= '1';
    wait for 1 ns; v(2) <= '1';
    wait for 1 ns; s <= 2;
    wait;
  end process;
  p1 : process begin wait on r.f; wakes_f <= wakes_f + 1; end process;
  p2 : process begin wait on r.\F\; wakes_xf <= wakes_xf + 1; end process;
  p3 : process begin wait on \S\; wakes_xs <= wakes_xs + 1; end process;
  p4 : process begin wait on s; wakes_s <= wakes_s + 1; end process;
  p5 : process begin wait on v(2); wakes_v <= wakes_v + 1; end process;
  p6 : process begin wait on av; wakes_av <= wakes_av + 1; end process;
  p7 : process begin wait on whole; wakes_alias <= wakes_alias + 1; end process;
  p8 : process begin waiter(s, wakes_p, 2); wait; end process;
  chk : process
  begin
    wait for 10 ns;
    report "f=" & integer'image(wakes_f) & " xf=" & integer'image(wakes_xf)
      & " xs=" & integer'image(wakes_xs) & " s=" & integer'image(wakes_s)
      & " v=" & integer'image(wakes_v) & " av=" & integer'image(wakes_av)
      & " alias=" & integer'image(wakes_alias) & " p=" & integer'image(wakes_p);
    assert wakes_f = 1 and wakes_xf = 1
      report "FAIL: record element waits" severity failure;
    assert wakes_xs = 1 and wakes_s = 2
      report "FAIL: extended and basic identifiers" severity failure;
    assert wakes_v = 1 and wakes_av = 1
      report "FAIL: element and element alias waits" severity failure;
    assert wakes_alias = 2 and wakes_p = 2
      report "FAIL: whole alias and signal parameter waits" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_weak_constant_compares_20261209 ====
-- IEEE 1076-2008 9.2.3, 16.7: a design in which no signal or variable ever
-- holds 'H', 'L', 'W' or '-' still compares strong values with those
-- literals exactly ('1' = 'H' is FALSE, '1' /= 'L' is TRUE, ?= treats 'H'
-- as '1'), and the logical operators read them through the std_logic tables
-- ('H' and '1' = '1', 'L' or '0' = '0', 'W' xor '1' = 'X'). The literals are
-- only compared or operated on, so they put no weak element into the design
-- (the static kernel then runs it without weak masks; the comparing
-- process keeps its own). rising_edge accepts 'H' as '1' only through
-- To_X01, never seen here.
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_weak_constant_compares_20261209 is
end entity;

architecture sim of vhdl_weak_constant_compares_20261209 is
  signal s : std_logic := '0';
  signal v : std_logic_vector(3 downto 0) := "0000";
  signal edges : natural := 0;
begin
  drive : process
  begin
    for i in 1 to 8 loop
      wait for 5 ns;
      s <= not s;
      v <= std_logic_vector'(v(2 downto 0) & not v(3));
    end loop;
    wait;
  end process;

  count : process (s)
  begin
    if rising_edge(s) then
      edges <= edges + 1;
    end if;
  end process;

  check : process
    variable ones, highs, lows, matches : natural := 0;
  begin
    for i in 1 to 8 loop
      wait on s;
      if s = 'H' then
        highs := highs + 1;
      end if;
      if s = 'L' then
        lows := lows + 1;
      end if;
      if s = '1' then
        ones := ones + 1;
      end if;
      if (s ?= 'H') = '1' then
        matches := matches + 1;
      end if;
      assert (s and 'H') = s report "FAIL: s and 'H'" severity failure;
      assert (s or 'L') = s report "FAIL: s or 'L'" severity failure;
      assert (s xor 'W') = 'X' report "FAIL: s xor 'W'" severity failure;
      assert v /= "HLHL" report "FAIL: v = HLHL" severity failure;
      assert v /= "----" report "FAIL: v = ----" severity failure;
    end loop;
    assert highs = 0 report "FAIL: highs " & integer'image(highs) severity failure;
    assert lows = 0 report "FAIL: lows " & integer'image(lows) severity failure;
    assert ones = 4 report "FAIL: ones " & integer'image(ones) severity failure;
    assert matches = 4 report "FAIL: matches " & integer'image(matches) severity failure;
    wait for 1 ns;
    assert edges = 4 report "FAIL: edges " & integer'image(edges) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_wide_signal_element_commits ====
-- IEEE 1076-2008 14.7.3.4: a signal has an event only when its value changes, and a process is sensitive to the
-- elements it reads. Writes to single elements of a large array signal: one word, two words, the same word twice,
-- a change taken back in the same cycle, and more words than a round saves one by one.
entity bf_vhdl_wide_signal_element_commits is
end entity;

architecture sim of bf_vhdl_wide_signal_element_commits is
  type memory is array (0 to 299) of natural range 0 to 65535;
  type wide is array (0 to 99) of bit_vector(47 downto 0);
  signal m : memory;
  signal w : wide;
  signal whole, part, last_old : natural := 0;
  signal copy : memory;
  signal copy7 : natural := 0;
  signal stored : bit_vector(47 downto 0);
begin
  process (m) begin
    whole <= whole + 1;
  end process;
  process (m(7)) begin
    part <= part + 1;
    last_old <= m'last_value(7);
  end process;
  readers : for i in memory'range generate
    copy(i) <= m(i);
  end generate;
  copy7 <= m(7);
  stored <= w(2);

  process
    variable total : natural;
  begin
    wait for 1 ns;
    assert whole = 1 and part = 1 report "start" severity failure;
    for i in 1 to 200 loop
      m(7) <= i;
      wait for 1 ns;
      assert copy7 = i and copy(7) = i and last_old = i - 1 report "element" severity failure;
    end loop;
    assert whole = 201 and part = 201 report "events" severity failure;
    for i in 1 to 200 loop
      m(i + 8) <= i;
      wait for 1 ns;
      assert copy(i + 8) = i report "other element" severity failure;
    end loop;
    assert whole = 401 and part = 201 report "no event of element 7" severity failure;
    -- The value a driver had is assigned again: no event.
    m(7) <= 5; m(8) <= 6;
    m(7) <= 200; m(8) <= 0;
    wait for 1 ns;
    assert whole = 401 and part = 201 report "taken back" severity failure;
    -- Two elements of one word and one of another.
    m(6) <= 11; m(7) <= 12; m(250) <= 13;
    wait for 1 ns;
    assert whole = 402 and part = 202 and copy(6) = 11 and copy(7) = 12 and copy(250) = 13
      report "three elements" severity failure;
    -- Many words in one cycle, then all of them.
    for i in 100 to 180 loop
      m(i) <= i + 1000;
    end loop;
    wait for 1 ns;
    total := 0;
    for i in 100 to 180 loop
      total := total + copy(i);
    end loop;
    assert total = 81 * 1140 and whole = 403 and part = 202 report "many" severity failure;
    m <= (7 => 12, others => 3);
    wait for 1 ns;
    assert copy(0) = 3 and copy(299) = 3 and whole = 404 and part = 202 report "all" severity failure;
    -- Elements that span two words.
    for i in 0 to 99 loop
      w(i) <= x"123456789ABC";
      w(i)(47 downto 40) <= x"FE";
      wait for 1 ns;
      assert w(i) = x"FE3456789ABC" report "wide element" severity failure;
      assert i = 99 or w((i + 1) mod 100) = x"000000000000" report "neighbour" severity failure;
    end loop;
    assert stored = x"FE3456789ABC" report "stored" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
