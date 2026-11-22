-- fsim: top=e2_audit_vital_3(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
