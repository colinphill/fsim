-- fsim: top=e2_audit_vital_4(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
