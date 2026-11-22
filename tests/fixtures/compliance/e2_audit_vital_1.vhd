-- fsim: top=e2_audit_vital_1(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.4 (VITAL_Primitives package body), logic-primitive FUNCTIONS: n-bit gates VitalAND/OR/XOR/NAND/NOR/XNOR (Data : std_logic_vector), body 20242-20312. Expected values: literal spot checks derived by hand from the body (vital2000.txt line numbers in
-- the comments), plus exhaustive sweeps against oracle functions transcribed from the cited body lines (the oracles use
-- std_logic_1164 operators exactly as the body does). The default ResultMap is the identity on UX01 (declaration
-- ('U','X','0','1')); custom maps check the ResultMap indexing.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_1 is
end entity;

architecture t of e2_audit_vital_1 is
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
    -- ---- literal spot checks (n-bit gates, body 20242-20312) ----
    ck(VitalAND("1H1"), '1', "AND 1H1 (20249-20253: 1 and H = 1)");
    ck(VitalAND("1U"), 'U', "AND 1U (1 and U = U)");
    ck(VitalAND("0U"), '0', "AND 0U (0 and U = 0)");
    ck(VitalAND("1Z"), 'X', "AND 1Z (1 and Z = X)");
    ck(VitalAND(nullv), '1', "AND null (result starts '1', 20249)");
    ck(VitalOR("0L0"), '0', "OR 0L0");
    ck(VitalOR("0U"), 'U', "OR 0U (0 or U = U)");
    ck(VitalOR("1U"), '1', "OR 1U (1 or U = 1)");
    ck(VitalOR("0W"), 'X', "OR 0W (0 or W = X)");
    ck(VitalOR(nullv), '0', "OR null (result starts '0', 20263)");
    ck(VitalXOR("11"), '0', "XOR 11");
    ck(VitalXOR("100"), '1', "XOR 100");
    ck(VitalXOR("1H"), '0', "XOR 1H (H -> 1)");
    ck(VitalXOR("1U"), 'U', "XOR 1U");
    ck(VitalXOR("1Z"), 'X', "XOR 1Z");
    ck(VitalXOR(nullv), '0', "XOR null (20277)");
    ck(VitalNAND("11"), '0', "NAND 11 (ResultMap(NOT '1'), 20295)");
    ck(VitalNAND("10"), '1', "NAND 10");
    ck(VitalNAND("1U"), 'U', "NAND 1U (NOT U = U)");
    ck(VitalNAND("1X"), 'X', "NAND 1X");
    ck(VitalNAND("0U"), '1', "NAND 0U (0 and U = 0, NOT -> 1)");
    ck(VitalNAND(nullv), '0', "NAND null (NOT '1')");
    ck(VitalNOR("00"), '1', "NOR 00 (20309)");
    ck(VitalNOR("01"), '0', "NOR 01");
    ck(VitalNOR("0X"), 'X', "NOR 0X");
    ck(VitalNOR("1U"), '0', "NOR 1U (1 or U = 1, NOT -> 0)");
    ck(VitalNOR(nullv), '1', "NOR null (NOT '0')");
    ck(VitalXNOR("11"), '1', "XNOR 11 (20334 NOT of the xor fold)");
    ck(VitalXNOR("10"), '0', "XNOR 10");
    ck(VitalXNOR("1X"), 'X', "XNOR 1X");
    ck(VitalXNOR("1U"), 'U', "XNOR 1U");
    ck(VitalXNOR(nullv), '1', "XNOR null (NOT '0')");
    -- custom ResultMap indexing (ResultMap(Result), 20253)
    ck(VitalAND("11", MAPL), 'H', "AND 11 MAPL ('1' -> map = H)");
    ck(VitalAND("10", MAPL), 'L', "AND 10 MAPL ('0' -> L)");
    ck(VitalAND("1X", MAPL), 'X', "AND 1X MAPL");
    ck(VitalAND("1U", MAPL), 'U', "AND 1U MAPL");
    ck(VitalOR("00", MAPS), '1', "OR 00 MAPS ('0' -> 1)");
    ck(VitalOR("1U", MAPS), '0', "OR 1U MAPS ('1' -> 0)");
    ck(VitalOR("0U", MAPS), 'X', "OR 0U MAPS ('U' -> X)");
    ck(VitalNAND("11", MAPL), 'L', "NAND 11 MAPL (NOT 1 = 0 -> L)");
    ck(VitalXNOR("11", MAPS), '0', "XNOR 11 MAPS (NOT 0 = 1 -> map = 0)");
    -- exhaustive: n-bit gates over every vector of length 2 and 3 (all nine values) vs the body fold
    for a in std_ulogic loop
      for b in std_ulogic loop
        v2(0) := a; v2(1) := b;
        ck(VitalAND(v2), o_fold(v2, 0), "AND " & imv(v2));
        ck(VitalOR(v2), o_fold(v2, 1), "OR " & imv(v2));
        ck(VitalXOR(v2), o_fold(v2, 2), "XOR " & imv(v2));
        ck(VitalNAND(v2), not o_fold(v2, 3), "NAND " & imv(v2));
        ck(VitalNOR(v2), not o_fold(v2, 4), "NOR " & imv(v2));
        ck(VitalXNOR(v2), not o_fold(v2, 2), "XNOR " & imv(v2));
        ck(VitalAND(v2, MAPL), mp(o_fold(v2, 0), MAPL), "AND/MAPL " & imv(v2));
        for c in std_ulogic loop
          v3(0) := a; v3(1) := b; v3(2) := c;
          ck(VitalAND(v3), o_fold(v3, 0), "AND " & imv(v3));
          ck(VitalOR(v3), o_fold(v3, 1), "OR " & imv(v3));
          ck(VitalXOR(v3), o_fold(v3, 2), "XOR " & imv(v3));
          ck(VitalNAND(v3), not o_fold(v3, 3), "NAND " & imv(v3));
          ck(VitalNOR(v3), not o_fold(v3, 4), "NOR " & imv(v3));
          ck(VitalXNOR(v3), not o_fold(v3, 2), "XNOR " & imv(v3));
        end loop;
      end loop;
      v1(0) := a;
      ck(VitalAND(v1), o_fold(v1, 0), "AND1 " & img(a));
      ck(VitalXNOR(v1), not o_fold(v1, 2), "XNOR1 " & img(a));
    end loop;
    assert ok report "vital-prim-1: FAIL (" & integer'image(nf) & " mismatches)" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
