-- fsim: top=e2_audit_synopsys_misc_4(test) std=1993
-- SPDX-License-Identifier: Apache-2.0
--
-- BD2 E2 D-a2 audit: Synopsys STD_LOGIC_MISC subprograms with no native lowering
-- in fsim (the lead implements them): strength_map and strength_map_z, Drive,
-- Sense, STD_LOGIC_VECTORtoBIT_VECTOR, STD_ULOGIC_VECTORtoBIT_VECTOR,
-- STD_ULOGICtoBIT (the gate functions fun_* are in e2_audit_synopsys_misc_8).
-- M:<line> = third_party/synopsys-ieee/std_logic_misc-body.vhdl.
-- strength_map(input, strn) = tbl_STRN_STD_ULOGIC(input, strn) (M:31-43, M:76-80);
-- strength_map_z uses tbl_STRN_STD_ULOGIC_Z (M:54-66, M:83-87).  Table order:
-- STD_ULOGIC = U X 0 1 Z W L H -; STRENGTH = strn_X01 strn_X0H strn_XL1 strn_X0Z
-- strn_XZ1 strn_WLH strn_WLZ strn_WZH strn_W0H strn_WL1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_misc.all;
entity e2_audit_synopsys_misc_4 is
end entity;

architecture test of e2_audit_synopsys_misc_4 is
  shared variable ok : boolean := true;
  function v(s : string) return std_logic_vector is
    variable r : std_logic_vector(s'length - 1 downto 0);
    variable k : integer := s'length - 1;
  begin
    for i in 0 to s'length - 1 loop
      case s(s'low + i) is
        when 'U' => r(k) := 'U'; when 'X' => r(k) := 'X';
        when '0' => r(k) := '0'; when '1' => r(k) := '1';
        when 'Z' => r(k) := 'Z'; when 'W' => r(k) := 'W';
        when 'L' => r(k) := 'L'; when 'H' => r(k) := 'H';
        when others => r(k) := '-';
      end case;
      k := k - 1;
    end loop;
    return r;
  end function;
  procedure cv1(got : std_logic_vector(0 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 1);
  begin
    for i in 0 to 0 loop
      r(i + 1) := t(std_ulogic'pos(got(0 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv2(got : std_logic_vector(1 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 2);
  begin
    for i in 0 to 1 loop
      r(i + 1) := t(std_ulogic'pos(got(1 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv3(got : std_logic_vector(2 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 3);
  begin
    for i in 0 to 2 loop
      r(i + 1) := t(std_ulogic'pos(got(2 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv4(got : std_logic_vector(3 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 4);
  begin
    for i in 0 to 3 loop
      r(i + 1) := t(std_ulogic'pos(got(3 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv7(got : std_logic_vector(6 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 7);
  begin
    for i in 0 to 6 loop
      r(i + 1) := t(std_ulogic'pos(got(6 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv8(got : std_logic_vector(7 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 8);
  begin
    for i in 0 to 7 loop
      r(i + 1) := t(std_ulogic'pos(got(7 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv9(got : std_logic_vector(8 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 9);
  begin
    for i in 0 to 8 loop
      r(i + 1) := t(std_ulogic'pos(got(8 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv16(got : std_logic_vector(15 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 16);
  begin
    for i in 0 to 15 loop
      r(i + 1) := t(std_ulogic'pos(got(15 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv32(got : std_logic_vector(31 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 32);
  begin
    for i in 0 to 31 loop
      r(i + 1) := t(std_ulogic'pos(got(31 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cb(got : boolean; exp : boolean; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & boolean'image(got) & " expected " & boolean'image(exp) severity error;
    end if;
  end procedure;
  procedure ci(got : integer; exp : integer; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & integer'image(got) & " expected " & integer'image(exp) severity error;
    end if;
  end procedure;
  function u(s : string) return std_ulogic_vector is
    variable r : std_ulogic_vector(s'length - 1 downto 0);
    variable k : integer := s'length - 1;
  begin
    for i in 0 to s'length - 1 loop
      case s(s'low + i) is
        when 'U' => r(k) := 'U'; when 'X' => r(k) := 'X';
        when '0' => r(k) := '0'; when '1' => r(k) := '1';
        when 'Z' => r(k) := 'Z'; when 'W' => r(k) := 'W';
        when 'L' => r(k) := 'L'; when 'H' => r(k) := 'H';
        when others => r(k) := '-';
      end case;
      k := k - 1;
    end loop;
    return r;
  end function;
  function sym(x : std_ulogic) return character is
    constant t : string(1 to 9) := "UX01ZWLH-";
  begin
    return t(std_ulogic'pos(x) + 1);
  end function;
  procedure cs(got : std_ulogic; exp : std_ulogic; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & sym(got) & " expected " & sym(exp) severity error;
    end if;
  end procedure;
  procedure cbit(got : bit; exp : bit; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & bit'image(got) & " expected " & bit'image(exp) severity error;
    end if;
  end procedure;
  procedure cvec(got : std_logic_vector; exp : string; nm : string) is
    variable r : string(1 to got'length);
    variable k : integer := got'left;
  begin
    for i in 1 to got'length loop
      r(i) := sym(got(k));
      k := k - 1;
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cuvec(got : std_ulogic_vector; exp : string; nm : string) is
    variable r : string(1 to got'length);
    variable k : integer := got'left;
  begin
    for i in 1 to got'length loop
      r(i) := sym(got(k));
      k := k - 1;
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cbv(got : bit_vector; exp : string; nm : string) is
    variable r : string(1 to got'length);
    variable k : integer := got'left;
  begin
    for i in 1 to got'length loop
      if got(k) = '1' then r(i) := '1'; else r(i) := '0'; end if;
      k := k - 1;
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_4: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure strn_row(inp : std_ulogic; row : string; z : boolean; nm : string) is
    variable got : std_logic;
  begin
    for i in 0 to 9 loop
      if z then
        got := strength_map_z(inp, STRENGTH'val(i));
      else
        got := strength_map(inp, STRENGTH'val(i));
      end if;
      if sym(got) /= row(i + 1) then
        ok := false;
        report "e2_audit_synopsys_misc_4: " & nm & " column " & integer'image(i) & " ("
          & STRENGTH'image(STRENGTH'val(i)) & ") got " & sym(got) & " expected " & row(i + 1) severity error;
      end if;
    end loop;
  end procedure;
begin
  process
    variable sl : std_logic;
    variable ul : std_logic_vector(8 downto 0);
    variable uu : std_ulogic_vector(8 downto 0);
    variable ul4 : std_logic_vector(3 downto 0);
    variable ul0 : std_logic_vector(0 downto 1);
    variable b : bit;
    variable bv : bit_vector(5 downto 0);
    variable bv4 : bit_vector(3 downto 0);
    variable bv2 : bit_vector(1 downto 0);
    variable bv1 : bit_vector(0 downto 0);
    variable bv5 : bit_vector(4 downto 0);
    variable unl : std_ulogic_vector(0 downto 1);
    variable ua : std_ulogic_vector(0 to 3) := "10UX";
    variable va : std_logic_vector(0 to 3) := "1011";
  begin

    -- ---- strength_map / strength_map_z, every input against every STRENGTH value
    strn_row('U', "UUUUUUUUUU", false, "strength_map input U: M:35 row");
    strn_row('X', "XXXXXWWWWW", false, "strength_map input X: M:36 row");
    strn_row('0', "00L0ZLLZ0L", false, "strength_map input 0: M:37 row");
    strn_row('1', "1H1Z1HZHH1", false, "strength_map input 1: M:38 row");
    strn_row('Z', "XXXXXWWWWW", false, "strength_map input Z: M:39 row");
    strn_row('W', "XXXXXWWWWW", false, "strength_map input W: M:40 row");
    strn_row('L', "00L0ZLLZ0L", false, "strength_map input L: M:41 row");
    strn_row('H', "1H1Z1HZHH1", false, "strength_map input H: M:42 row");
    strn_row('-', "XXXXXWWWWW", false, "strength_map input -: M:43 row");
    strn_row('U', "UUUUUUUUUU", true, "strength_map_z input U: M:58 row");
    strn_row('X', "XXXXXWWWWW", true, "strength_map_z input X: M:59 row");
    strn_row('0', "00L0ZLLZ0L", true, "strength_map_z input 0: M:60 row");
    strn_row('1', "1H1Z1HZHH1", true, "strength_map_z input 1: M:61 row");
    strn_row('Z', "ZZZZZZZZZZ", true, "strength_map_z input Z: M:62 row");
    strn_row('W', "XXXXXWWWWW", true, "strength_map_z input W: M:63 row");
    strn_row('L', "00L0ZLLZ0L", true, "strength_map_z input L: M:64 row");
    strn_row('H', "1H1Z1HZHH1", true, "strength_map_z input H: M:65 row");
    strn_row('-', "XXXXXWWWWW", true, "strength_map_z input -: M:66 row");
    -- ---- Drive (M:98-122): result is (V'length-1 downto 0) of the same elements
    ul := Drive(u("UX01ZWLH-")); cvec(ul, "UX01ZWLH-", "Drive ulv -> slv elements (M:112-122)");
    cb(ul'left = 8 and ul'right = 0, true, "Drive ulv result range 8 downto 0");
    ul4 := Drive(ua); cvec(ul4, "10UX", "Drive of an ascending 0 to 3 operand: positional copy, result 3 downto 0 (M:116)");
    cb(ul4'left = 3 and ul4'right = 0, true, "Drive ascending operand result range 3 downto 0");
    ul0 := Drive(unl); cb(ul0'length = 0, true, "Drive null ulv gives null slv");
    -- ---- Sense scalar (M:135-148): Z -> vZ, U -> vU, - -> vDC, others unchanged
    sl := Sense('Z', '0', '1', 'X'); cs(sl, '0', "Sense Z -> vZ");
    sl := Sense('U', '0', '1', 'X'); cs(sl, '1', "Sense U -> vU");
    sl := Sense('-', '0', '1', 'W'); cs(sl, 'W', "Sense - -> vDC");
    sl := Sense('X', '0', '1', '0'); cs(sl, 'X', "Sense X unchanged");
    sl := Sense('W', '0', '1', '0'); cs(sl, 'W', "Sense W unchanged");
    sl := Sense('L', '1', '1', '1'); cs(sl, 'L', "Sense L unchanged");
    sl := Sense('H', '0', '0', '0'); cs(sl, 'H', "Sense H unchanged");
    sl := Sense('0', '1', '1', '1'); cs(sl, '0', "Sense 0 unchanged");
    sl := Sense('1', '0', '0', '0'); cs(sl, '1', "Sense 1 unchanged");
    sl := Sense('Z', 'Z', 'U', '-'); cs(sl, 'Z', "Sense Z -> vZ = Z");
    -- ---- Sense vectors (M:152-233): element-wise, result (V'length-1 downto 0)
    ul := Sense(u("ZU-X01WLH"), '0', '1', 'W'); cvec(ul, "01WX01WLH", "Sense ulv -> slv: Z->vZ=0, U->vU=1, -->vDC=W, rest unchanged (M:152-170)");
    cb(ul'left = 8 and ul'right = 0, true, "Sense ulv->slv result range 8 downto 0");
    uu := Sense(u("ZU-X01WLH"), '1', '0', 'Z'); cuvec(uu, "10ZX01WLH", "Sense ulv -> ulv: Z->1, U->0, -->Z (M:173-191)");
    ul := Sense(v("ZU-X01WLH"), 'X', 'X', '1'); cvec(ul, "XX1X01WLH", "Sense slv -> slv: Z->X, U->X, -->1 (M:194-212)");
    uu := Sense(v("ZU-X01WLH"), '0', '0', '0'); cuvec(uu, "000X01WLH", "Sense slv -> ulv: Z->0, U->0, -->0 (M:215-233)");
    ul4 := Sense(ua, '0', '1', '0'); cvec(ul4, "101X", "Sense of an ascending operand 10UX keeps positional order: U->vU=1 (M:155-156)");
    ul0 := Sense(unl, '0', '1', '0'); cb(ul0'length = 0, true, "Sense null ulv gives null slv");
    -- ---- STD_ULOGICtoBIT (M:442-506)
    b := STD_ULOGICtoBIT('0'); cbit(b, '0', "toBIT 0");
    b := STD_ULOGICtoBIT('L'); cbit(b, '0', "toBIT L -> 0 (M:454)");
    b := STD_ULOGICtoBIT('1'); cbit(b, '1', "toBIT 1");
    b := STD_ULOGICtoBIT('H'); cbit(b, '1', "toBIT H -> 1 (M:456)");
    b := STD_ULOGICtoBIT('X'); cbit(b, '0', "toBIT X default: 0 + warning (M:458-466)");
    b := STD_ULOGICtoBIT('X', vX => '1', Xflag => true); cbit(b, '1', "toBIT X with Xflag -> vX (M:459-460)");
    b := STD_ULOGICtoBIT('X', vX => '1'); cbit(b, '0', "toBIT X: vX ignored without Xflag");
    b := STD_ULOGICtoBIT('W', vX => '1', Xflag => true); cbit(b, '1', "toBIT W with Xflag -> vX (M:467-469)");
    b := STD_ULOGICtoBIT('W'); cbit(b, '0', "toBIT W default 0");
    b := STD_ULOGICtoBIT('Z', vZ => '1', Zflag => true); cbit(b, '1', "toBIT Z with Zflag -> vZ (M:476-478)");
    b := STD_ULOGICtoBIT('Z', vZ => '1', vX => '1'); cbit(b, '0', "toBIT Z without Zflag: 0 (vZ ignored)");
    b := STD_ULOGICtoBIT('U', vU => '1', Uflag => true); cbit(b, '1', "toBIT U with Uflag -> vU (M:485-487)");
    b := STD_ULOGICtoBIT('U', vU => '1', Xflag => true); cbit(b, '0', "toBIT U: only Uflag selects vU");
    b := STD_ULOGICtoBIT('-', vDC => '1', DCflag => true); cbit(b, '1', "toBIT - with DCflag -> vDC (M:494-496)");
    b := STD_ULOGICtoBIT('-', vDC => '1'); cbit(b, '0', "toBIT - default 0");
    -- ---- STD_LOGIC_VECTORtoBIT_VECTOR (M:256-325) and STD_ULOGIC_VECTORtoBIT_VECTOR (M:349-418)
    bv4 := STD_LOGIC_VECTORtoBIT_VECTOR(v("01LH")); cbv(bv4, "0101", "slv->bv 01LH: L=0 H=1 (M:272-275)");
    bv4 := STD_LOGIC_VECTORtoBIT_VECTOR(v("XWZU")); cbv(bv4, "0000", "slv->bv XWZU defaults all 0 + warnings (M:276-319)");
    bv2 := STD_LOGIC_VECTORtoBIT_VECTOR(v("X-"), vX => '1', vDC => '1'); cbv(bv2, "00", "slv->bv flags false: vX and vDC ignored");
    bv2 := STD_LOGIC_VECTORtoBIT_VECTOR(v("XW"), vX => '1', Xflag => true); cbv(bv2, "11", "slv->bv X and W take vX with Xflag (M:277-278, M:286-287)");
    bv1 := STD_LOGIC_VECTORtoBIT_VECTOR(v("Z"), vZ => '1', Zflag => true); cbv(bv1, "1", "slv->bv Z with Zflag -> vZ (M:295-296)");
    bv1 := STD_LOGIC_VECTORtoBIT_VECTOR(v("U"), vU => '1', Uflag => true); cbv(bv1, "1", "slv->bv U with Uflag -> vU (M:304-305)");
    bv1 := STD_LOGIC_VECTORtoBIT_VECTOR(v("-"), vDC => '1', DCflag => true); cbv(bv1, "1", "slv->bv - with DCflag -> vDC (M:313-314)");
    bv := STD_LOGIC_VECTORtoBIT_VECTOR(v("XZU-10"), vX => '1', vZ => '0', vU => '1', vDC => '0',
        Xflag => true, Zflag => true, Uflag => true, DCflag => true);
    cbv(bv, "101010", "slv->bv all flags: X->vX=1 Z->vZ=0 U->vU=1 -->vDC=0, then 1, 0");
    bv4 := STD_LOGIC_VECTORtoBIT_VECTOR(va); cbv(bv4, "1011", "slv->bv ascending operand: positional, result 3 downto 0 (M:265-266)");
    cb(bv4'left = 3 and bv4'right = 0, true, "slv->bv result range 3 downto 0");
    bv4 := STD_ULOGIC_VECTORtoBIT_VECTOR(u("01LH")); cbv(bv4, "0101", "ulv->bv 01LH (M:365-368)");
    bv5 := STD_ULOGIC_VECTORtoBIT_VECTOR(u("XWZU-"), vX => '1', vZ => '1', vU => '1', vDC => '1',
        Xflag => true, Zflag => false, Uflag => true, DCflag => false);
    cbv(bv5, "11010", "ulv->bv X,W via Xflag -> 1; Z flag off -> 0; U flag on -> 1; DC flag off -> 0");
    bv5 := STD_ULOGIC_VECTORtoBIT_VECTOR(u("XWZU-")); cbv(bv5, "00000", "ulv->bv defaults all 0");

    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
