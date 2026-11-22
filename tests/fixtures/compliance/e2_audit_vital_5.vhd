-- fsim: top=e2_audit_vital_5(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
