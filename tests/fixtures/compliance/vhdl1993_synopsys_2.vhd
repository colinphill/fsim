-- fsim: top=e2_audit_synopsys_misc_4(test) top=e2_audit_synopsys_misc_5(test) top=e2_audit_synopsys_misc_6(test) top=e2_audit_synopsys_misc_7(test) top=e2_audit_synopsys_misc_8(test) top=e2_synopsys_arith_conversions(tb) top=e2_synopsys_arith_mixed_operators(tb) top=e2_synopsys_conv_integer(tb) top=e2_synopsys_shift_reduce(tb) top=e2_synopsys_signed_package(tb) top=e2_synopsys_unsigned_package(tb) top=vhdl_textio_bitvector_93_20261013(sim) top=vhdl_textio_side_1993_batch56(sim) top=vhdl_time_literals_and_scalar_types(sim) top=vhdl_time_unit_names_batch58(test) top=vhdl_time_unit_names_coarse_batch58(test) top=d8_type_definition_bounds(test) top=typed_file_character_array_read_roundtrip_batch56(sim) top=typed_file_long_row_roundtrip(sim) top=typed_file_string_write_roundtrip(sim) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== e2_audit_synopsys_misc_4 ====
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


-- ==== e2_audit_synopsys_misc_5 ====
--
-- BD2 E2 D-a2 audit: Synopsys STD_LOGIC_UNSIGNED operators whose second operand
-- is a STD_LOGIC scalar (std_logic_unsigned.vhdl U:125-139 "+", U:162-179 "-"),
-- over std_logic_arith.vhdl A:754-770 (+ UNSIGNED,STD_ULOGIC) and A:1009-1028
-- (- UNSIGNED,STD_ULOGIC).  Citations A: = std_logic_arith.vhdl, U: = std_logic_unsigned.vhdl.
-- Metavalue rule: MAKE_BINARY (A:230-238) maps X/U/Z/W/- to X, L->0, H->1.
-- The scalar operands are std_logic variables (s1 = '1', sx = 'X', sh = 'H');
-- the character-literal form is e2_audit_synopsys_misc_7.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;
use ieee.std_logic_unsigned.all;
entity e2_audit_synopsys_misc_5 is
end entity;

architecture test of e2_audit_synopsys_misc_5 is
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
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_5: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cb(got : boolean; exp : boolean; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_5: " & nm & " got " & boolean'image(got) & " expected " & boolean'image(exp) severity error;
    end if;
  end procedure;
  procedure ci(got : integer; exp : integer; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_5: " & nm & " got " & integer'image(got) & " expected " & integer'image(exp) severity error;
    end if;
  end procedure;
begin
  process
    variable s1 : std_logic := '1';
    variable sx : std_logic := 'X';
    variable sh : std_logic := 'H';
    variable r8 : std_logic_vector(7 downto 0);
    variable a8 : std_logic_vector(7 downto 0);
  begin
    a8 := v("11111111"); r8 := a8 + s1; cv8(r8, "00000000", "add vec+s1 255+1 (U:125-131 -> A:754-761 unsigned_plus(CONV_UNSIGNED(L,len), CONV_UNSIGNED(sul,len)); CONV_UNSIGNED(sul) A:2231-2242 puts the bit in bit 0)");
    a8 := v("00000010"); r8 := s1 + a8; cv8(r8, "00000011", "add s1+vec (U:133-139; A:763-770)");
    a8 := v("00000001"); r8 := a8 + sx; cv8(r8, "XXXXXXXX", "add vec+sx -> CONV_UNSIGNED(X) all X, unsigned_plus A(left)=sx -> all X (A:2231-2242)");
    a8 := v("00000001"); r8 := a8 + sh; cv8(r8, "00000010", "add vec+sh (H = 1, tbl_BINARY A:217)");
    a8 := v("00000000"); r8 := a8 - s1; cv8(r8, "11111111", "sub vec-s1 0-1: 9-bit minus, CONV_UNSIGNED low 8 (A:1009-1017)");
    a8 := v("00000000"); r8 := s1 - a8; cv8(r8, "00000001", "sub s1-vec (A:1020-1028)");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_misc_6 ====
--
-- BD2 E2 D-a2 audit: Synopsys STD_LOGIC_TEXTIO (third_party/synopsys-ieee/
-- std_logic_textio.vhdl, 1993 edition; T:<line> = that file).  Audited: READ,
-- WRITE, HREAD, HWRITE, OREAD, OWRITE on STD_ULOGIC / STD_ULOGIC_VECTOR /
-- STD_LOGIC_VECTOR, good and bad reads, leftover line text, justification.
-- fsim has no native lowering for these subprograms (the lead implements
-- them); every expected value is read from the body:
--  * READ scalar/vector skip ' ', CR and HT only (T:95-98, T:117-120), accept
--    the nine upper-case STD_ULOGIC characters only (T:85-87: 'x' is ERROR),
--    and on a bad character return all 'U' with GOOD false (T:100-102,
--    T:122-126).  The vector reader reads its first character after the
--    skipping, then the other length-1 characters as one string with no
--    skipping (T:128), so an embedded blank is a bad character.
--  * WRITE maps each element through "UX01ZWLH-" and writes the string with
--    JUSTIFIED and FIELD (T:201-217, T:234-238).
--  * HREAD/OREAD of a vector read length/4 (length/3) digits, 'a'-'f' accepted
--    (T:275-280); a bad digit, a short line or a length that is not a multiple
--    returns GOOD false and leaves the BIT_VECTOR unassigned, so the
--    wrappers' fresh temporary keeps its initial '0' elements and VALUE
--    becomes all '0' (T:546-558, T:590-602).  A length that is not a multiple
--    returns before reading, leaving the line untouched (T:338-341, T:481-484).
--  * HWRITE/OWRITE convert with TO_BITVECTOR (X, Z, W, U, - become '0',
--    L becomes '0', H becomes '1') and write one hex/octal digit per 4/3 bits
--    (T:372-408, T:515-543, T:560-564, T:582-586, T:604-608, T:626-630).
-- Calls that the body reports with an assertion of default severity ERROR
-- (READ of a non-STD_ULOGIC character without GOOD, odd-length HREAD without
-- GOOD) are not exercised.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_textio.all;
use std.textio.all;

entity e2_audit_synopsys_misc_6 is
end entity;

architecture test of e2_audit_synopsys_misc_6 is
  shared variable ok : boolean := true;
  function sym(x : std_ulogic) return character is
    constant t : string(1 to 9) := "UX01ZWLH-";
  begin
    return t(std_ulogic'pos(x) + 1);
  end function;
  -- the unread text of a line (a constant formal cannot be of an access type, 6.5.2: variable class)
  procedure cl(variable l : inout line; exp : string; nm : string) is
    variable r : line;
  begin
    if l = null then
      r := new string'("");
    else
      r := new string'(l.all);
    end if;
    if r.all /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_6: " & nm & " line got [" & r.all & "] expected [" & exp & "]" severity error;
    end if;
    deallocate(r);
  end procedure;
  procedure cg(got : boolean; exp : boolean; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_6: " & nm & " good got " & boolean'image(got) & " expected " & boolean'image(exp) severity error;
    end if;
  end procedure;
  procedure cs(got : std_ulogic; exp : std_ulogic; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_6: " & nm & " got " & sym(got) & " expected " & sym(exp) severity error;
    end if;
  end procedure;
  procedure cu(got : std_ulogic_vector; exp : string; nm : string) is
    variable r : string(1 to got'length);
    variable k : integer := got'left;
  begin
    for i in 1 to got'length loop
      r(i) := sym(got(k));
      if got'ascending then k := k + 1; else k := k - 1; end if;
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_6: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cl9(got : std_logic_vector; exp : string; nm : string) is
    variable r : string(1 to got'length);
    variable k : integer := got'left;
  begin
    for i in 1 to got'length loop
      r(i) := sym(got(k));
      if got'ascending then k := k + 1; else k := k - 1; end if;
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_6: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
begin
  process
    variable l : line;
    variable g : boolean;
    variable c : std_ulogic;
    variable u1 : std_ulogic_vector(0 downto 0);
    variable u3 : std_ulogic_vector(2 downto 0);
    variable u3a : std_ulogic_vector(0 to 2);
    variable u4 : std_ulogic_vector(3 downto 0);
    variable u8 : std_ulogic_vector(7 downto 0);
    variable u9 : std_ulogic_vector(8 downto 0);
    variable s4 : std_logic_vector(3 downto 0);
    variable s3 : std_logic_vector(2 downto 0);
    variable s3a : std_logic_vector(0 to 2);
    variable s6 : std_logic_vector(5 downto 0);
    variable s8 : std_logic_vector(7 downto 0);
    variable s8a : std_logic_vector(0 to 7);
    variable s12 : std_logic_vector(11 downto 0);
    variable s4a : std_logic_vector(0 to 3);
  begin
    -- ---- READ STD_ULOGIC with GOOD (T:92-107)
    l := new string'("1");
    read(l, c, g); cs(c, '1', "read scalar 1"); cg(g, true, "read scalar 1"); cl(l, "", "read scalar 1");
    l := new string'("UX01ZWLH-");
    read(l, c, g); cs(c, 'U', "read U"); cg(g, true, "read U");
    read(l, c, g); cs(c, 'X', "read X"); cg(g, true, "read X");
    read(l, c, g); cs(c, '0', "read 0"); cg(g, true, "read 0");
    read(l, c, g); cs(c, '1', "read 1"); cg(g, true, "read 1");
    read(l, c, g); cs(c, 'Z', "read Z"); cg(g, true, "read Z");
    read(l, c, g); cs(c, 'W', "read W"); cg(g, true, "read W");
    read(l, c, g); cs(c, 'L', "read L"); cg(g, true, "read L");
    read(l, c, g); cs(c, 'H', "read H"); cg(g, true, "read H");
    read(l, c, g); cs(c, '-', "read -"); cg(g, true, "read -");
    cl(l, "", "read nine symbols consumed");
    l := new string'(" " & HT & CR & "X1");
    read(l, c, g); cs(c, 'X', "read skips blank HT CR (T:95-98)"); cg(g, true, "read skip"); cl(l, "1", "read skip leaves 1");
    l := new string'(character'val(160) & "1");
    read(l, c, g); cs(c, 'U', "read: NBSP is not skipped by the body (T:97) and is an ERROR character"); cg(g, false, "read NBSP"); cl(l, "1", "read NBSP consumed one");
    l := new string'(CR & "1");
    read(l, c, g); cs(c, '1', "read skips a lone CR (T:97)"); cg(g, true, "read CR skip"); cl(l, "", "read CR skip consumed");
    l := new string'("x");
    read(l, c, g); cs(c, 'U', "read lower-case x is ERROR: value U (T:100-102)"); cg(g, false, "read lower-case x"); cl(l, "", "read lower-case consumed");
    l := new string'("QX");
    read(l, c, g); cs(c, 'U', "read Q bad: value U"); cg(g, false, "read Q"); cl(l, "X", "read Q consumed only Q");
    l := new string'("H");
    read(l, c); cs(c, 'H', "read scalar without GOOD (T:145-159)"); cl(l, "", "read scalar no good consumed");
    -- ---- READ STD_ULOGIC_VECTOR with GOOD (T:109-143)
    l := new string'("1X0");
    read(l, u3, g); cu(u3, "1X0", "read ulv 1X0"); cg(g, true, "read ulv 1X0"); cl(l, "", "read ulv consumed");
    l := new string'("  10Z-");
    read(l, u4, g); cu(u4, "10Z-", "read ulv skips leading blanks"); cg(g, true, "read ulv skip"); cl(l, "", "read ulv skip consumed");
    l := new string'("1X0 Z");
    read(l, u3, g); cu(u3, "1X0", "read ulv leaves tail"); cg(g, true, "read ulv tail"); cl(l, " Z", "read ulv tail text");
    l := new string'("UX01ZWLH-");
    read(l, u9, g); cu(u9, "UX01ZWLH-", "read ulv nine symbols"); cg(g, true, "read ulv nine");
    l := new string'("1 0");
    read(l, u3, g); cu(u3, "UUU", "read ulv with embedded blank: ' ' is ERROR (T:128-135)"); cg(g, false, "read ulv blank"); cl(l, "", "read ulv blank consumed all");
    l := new string'("Q10");
    read(l, u3, g); cu(u3, "UUU", "read ulv bad first char"); cg(g, false, "read ulv bad first"); cl(l, "10", "read ulv bad first consumed one");
    l := new string'("1Q0");
    read(l, u3, g); cu(u3, "UUU", "read ulv bad later char"); cg(g, false, "read ulv bad later"); cl(l, "", "read ulv bad later consumed all");
    l := new string'("H");
    read(l, u1, g); cu(u1, "H", "read ulv length 1 (T:112 null string)"); cg(g, true, "read ulv length 1");
    l := new string'("10X");
    read(l, u3a, g); cu(u3a, "10X", "read ulv ascending value: positional, VALUE(0)='1' (T:137-141)"); cg(g, true, "read ulv ascending");
    cs(u3a(0), '1', "read ulv ascending element 0");
    cs(u3a(2), 'X', "read ulv ascending element 2");
    l := new string'("10X");
    read(l, u3, g);
    cs(u3(2), '1', "read ulv descending: left element is the first character");
    cs(u3(0), 'X', "read ulv descending: right element is the last character");
    -- ---- READ STD_LOGIC_VECTOR (T:220-232)
    l := new string'("01ZX");
    read(l, s4, g); cl9(s4, "01ZX", "read slv 01ZX"); cg(g, true, "read slv");
    l := new string'("01QX");
    read(l, s4, g); cl9(s4, "UUUU", "read slv bad char"); cg(g, false, "read slv bad");
    l := new string'("10X");
    read(l, s3a, g); cl9(s3a, "10X", "read slv ascending"); cg(g, true, "read slv ascending");
    l := new string'("0110");
    read(l, s4);
    cl9(s4, "0110", "read slv without GOOD (T:220-225)");
    l := new string'("0110");
    read(l, u4);
    cu(u4, "0110", "read ulv without GOOD (T:162-199)");
    -- ---- WRITE (T:201-217, T:234-238)
    l := null;
    c := 'U'; write(l, c); c := 'X'; write(l, c); c := '0'; write(l, c);
    c := '1'; write(l, c); c := 'Z'; write(l, c); c := 'W'; write(l, c);
    c := 'L'; write(l, c); c := 'H'; write(l, c); c := '-'; write(l, c);
    cl(l, "UX01ZWLH-", "write nine scalars (T:204 MVL9_to_char)");
    c := 'U';
    l := null; write(l, c, RIGHT, 3); cl(l, "  U", "write scalar right 3 (T:201-205)");
    l := null; write(l, c, LEFT, 3); cl(l, "U  ", "write scalar left 3");
    c := 'Z';
    l := null; write(l, c); cl(l, "Z", "write scalar default field");
    l := null; write(l, std_ulogic'('X')); cl(l, "X", "write of a qualified STD_ULOGIC literal selects the STD_ULOGIC overload");
    l := null; write(l, std_ulogic'('U'), RIGHT, 3); cl(l, "  U", "write qualified literal right 3");
    u4 := "10XZ";
    l := null; write(l, u4); cl(l, "10XZ", "write ulv");
    l := null; write(l, u4, RIGHT, 6); cl(l, "  10XZ", "write ulv right 6");
    l := null; write(l, u4, LEFT, 6); cl(l, "10XZ  ", "write ulv left 6");
    l := null; write(l, u4, RIGHT, 2); cl(l, "10XZ", "write ulv field smaller than length does not truncate");
    u9 := "UX01ZWLH-";
    l := null; write(l, u9); cl(l, "UX01ZWLH-", "write ulv nine symbols");
    s4a := "1X0Z";
    l := null; write(l, s4a); cl(l, "1X0Z", "write slv ascending is positional (T:211-215)");
    s4 := "LHWU";
    l := null; write(l, s4); cl(l, "LHWU", "write slv LHWU");
    l := null; write(l, s4, RIGHT, 5); cl(l, " LHWU", "write slv right 5 (T:237 passes JUSTIFIED and FIELD)");
    -- ---- HWRITE (T:372-408, T:560-564, T:582-586)
    s8 := "10101111";
    l := null; hwrite(l, s8); cl(l, "AF", "hwrite slv 10101111 = AF");
    l := null; hwrite(l, s8, RIGHT, 5); cl(l, "   AF", "hwrite slv right 5");
    l := null; hwrite(l, s8, LEFT, 5); cl(l, "AF   ", "hwrite slv left 5");
    s12 := "111100001010";
    l := null; hwrite(l, s12); cl(l, "F0A", "hwrite 12 bits F0A");
    s4 := "XZ01";
    l := null; hwrite(l, s4); cl(l, "1", "hwrite XZ01: TO_BITVECTOR maps X, Z to 0 -> 0001");
    s4 := "LH10";
    l := null; hwrite(l, s4); cl(l, "6", "hwrite LH10: L=0 H=1 -> 0110");
    s4 := "WU-1";
    l := null; hwrite(l, s4); cl(l, "1", "hwrite WU-1: W, U, - map to 0 -> 0001");
    u8 := "00111100";
    l := null; hwrite(l, u8); cl(l, "3C", "hwrite ulv 3C (T:560-564)");
    u4 := "1001";
    l := null; hwrite(l, u4); cl(l, "9", "hwrite ulv 9");
    s8 := "00000000";
    l := null; hwrite(l, s8); cl(l, "00", "hwrite zero");
    s8a := "11110000";
    l := null; hwrite(l, s8a); cl(l, "F0", "hwrite ascending is positional (T:376)");
    -- ---- HREAD (T:291-369, T:546-558, T:568-580)
    l := new string'("AF");
    hread(l, s8, g); cl9(s8, "10101111", "hread AF"); cg(g, true, "hread AF"); cl(l, "", "hread AF consumed");
    l := new string'("af");
    hread(l, s8, g); cl9(s8, "10101111", "hread lower-case af (T:275-280)"); cg(g, true, "hread af");
    l := new string'("  3C");
    hread(l, s8, g); cl9(s8, "00111100", "hread skips blanks"); cg(g, true, "hread skip");
    l := new string'("AF 12");
    hread(l, s8, g); cl9(s8, "10101111", "hread leaves tail"); cg(g, true, "hread tail"); cl(l, " 12", "hread tail text");
    l := new string'("A");
    hread(l, s4, g); cl9(s4, "1010", "hread 4 bits one digit (T:296 null string)"); cg(g, true, "hread 4 bits");
    l := new string'("5A");
    hread(l, u8, g); cu(u8, "01011010", "hread ulv 5A (T:546-551)"); cg(g, true, "hread ulv");
    l := new string'("F0A");
    hread(l, s12, g); cl9(s12, "111100001010", "hread 12 bits"); cg(g, true, "hread 12");
    l := new string'("0G");
    hread(l, s8, g); cl9(s8, "00000000", "hread bad second digit: value stays the wrapper's initial zeros (T:546-551, T:360-366)"); cg(g, false, "hread bad digit");
    l := new string'("G0");
    hread(l, s8, g); cl9(s8, "00000000", "hread bad first digit (T:348-352)"); cg(g, false, "hread bad first"); cl(l, "0", "hread bad first consumed one");
    l := new string'("1F");
    hread(l, s6, g); cl9(s6, "000000", "hread 6 bits not a multiple of 4: GOOD false (T:338-341)"); cg(g, false, "hread odd length"); cl(l, "1F", "hread odd length leaves the line untouched");
    l := new string'("A");
    hread(l, s8, g); cl9(s8, "00000000", "hread short line: read(L, s, ok) false (T:354-357)"); cg(g, false, "hread short line");
    l := new string'("1A");
    hread(l, s8a, g); cl9(s8a, "00011010", "hread ascending value: positional (T:328)"); cg(g, true, "hread ascending");
    l := new string'("12");
    hread(l, s8); cl9(s8, "00010010", "hread without GOOD (T:568-573)");
    -- ---- OWRITE (T:515-543, T:604-608, T:626-630)
    s6 := "101111";
    l := null; owrite(l, s6); cl(l, "57", "owrite 101111 = 57");
    l := null; owrite(l, s6, LEFT, 4); cl(l, "57  ", "owrite left 4");
    l := null; owrite(l, s6, RIGHT, 4); cl(l, "  57", "owrite right 4");
    s6 := "XZ0111";
    l := null; owrite(l, s6); cl(l, "07", "owrite XZ0111: X, Z map to 0 -> 000 111");
    s6 := "LH0HLH";
    l := null; owrite(l, s6); cl(l, "25", "owrite LH0HLH: 010 101 (T:530)");
    u9 := "001010011";
    l := null; owrite(l, u9); cl(l, "123", "owrite ulv 001 010 011 (T:604-608)");
    s3 := "111";
    l := null; owrite(l, s3); cl(l, "7", "owrite 3 bits");
    -- ---- OREAD (T:434-512, T:590-630)
    l := new string'("57");
    oread(l, s6, g); cl9(s6, "101111", "oread 57"); cg(g, true, "oread 57"); cl(l, "", "oread 57 consumed");
    l := new string'("  07 1");
    oread(l, s6, g); cl9(s6, "000111", "oread skips blanks"); cg(g, true, "oread skip"); cl(l, " 1", "oread tail text");
    l := new string'("7");
    oread(l, s3, g); cl9(s3, "111", "oread 3 bits one digit"); cg(g, true, "oread 3 bits");
    l := new string'("123");
    oread(l, u9, g); cu(u9, "001010011", "oread ulv 123 (T:590-595)"); cg(g, true, "oread ulv");
    l := new string'("58");
    oread(l, s6, g); cl9(s6, "000000", "oread bad digit 8: zeros (T:503-508)"); cg(g, false, "oread bad digit");
    l := new string'("85");
    oread(l, s6, g); cl9(s6, "000000", "oread bad first digit (T:491-495)"); cg(g, false, "oread bad first"); cl(l, "5", "oread bad first consumed one");
    l := new string'("17");
    oread(l, s8, g); cl9(s8, "00000000", "oread 8 bits not a multiple of 3: GOOD false (T:481-484)"); cg(g, false, "oread odd length"); cl(l, "17", "oread odd length leaves the line untouched");
    l := new string'("7");
    oread(l, s6, g); cl9(s6, "000000", "oread short line (T:497-501)"); cg(g, false, "oread short line");
    l := new string'("52");
    oread(l, s6); cl9(s6, "101010", "oread without GOOD (T:612-617)");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_misc_7 ====
--
-- BD2 E2 D-a2 audit: Synopsys STD_LOGIC_UNSIGNED "+" and "-" whose
-- STD_LOGIC_VECTOR operand is itself a function-call result and whose other operand
-- is a STD_LOGIC (std_logic_unsigned.vhdl U:125-139 "+", U:162-179 "-" over
-- std_logic_arith.vhdl A:754-770, A:1009-1028; A: = std_logic_arith.vhdl).  Same
-- values as misc_5 (which routes the vector through a variable): the operand form
-- must not change the result.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;
use ieee.std_logic_unsigned.all;
entity e2_audit_synopsys_misc_7 is
end entity;

architecture test of e2_audit_synopsys_misc_7 is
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
      report "e2_audit_synopsys_misc_7: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_7: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_7: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_7: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_7: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_7: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_7: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_7: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_7: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cb(got : boolean; exp : boolean; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_7: " & nm & " got " & boolean'image(got) & " expected " & boolean'image(exp) severity error;
    end if;
  end procedure;
  procedure ci(got : integer; exp : integer; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_7: " & nm & " got " & integer'image(got) & " expected " & integer'image(exp) severity error;
    end if;
  end procedure;
begin
  process
    variable s1 : std_logic := '1';
    variable r8 : std_logic_vector(7 downto 0);
  begin
    r8 := v("11111111") + s1;
    cv8(r8, "00000000", "add call+s1 255+1 (U:125-131 -> A:754-761)");
    r8 := s1 + v("00000010");
    cv8(r8, "00000011", "add s1+call (U:133-139 -> A:763-770)");
    r8 := v("00000000") - s1;
    cv8(r8, "11111111", "sub call-s1 0-1 (U:162-168 -> A:1009-1017: 9-bit minus, CONV_UNSIGNED low 8)");
    r8 := v("0000000X") + s1;
    cv8(r8, "XXXXXXXX", "add call(X)+s1 -> all X (A:259-285, unsigned_plus)");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_misc_8 ====
--
-- BD2 E2 D-a2 audit: Synopsys STD_LOGIC_MISC gate functions with no native lowering
-- in fsim (the lead implements them): fun_BUF3S, fun_BUF3SL, fun_MUX2x1,
-- fun_MAJ23, fun_WiredX.  M:<line> = third_party/synopsys-ieee/std_logic_misc-body.vhdl.
-- fun_BUF3S = tbl_BUF3S(Strn, Enable, Input) (M:622-667); fun_BUF3SL =
-- tbl_BUF3SL(Strn, Enable, Input) (M:676-721); fun_MUX2x1 =
-- tbl_MUX2x1(Input1, Sel, Input0) (M:730-751); fun_MAJ23 =
-- tbl_MAJ23(Input0, Input1, Input2) (M:764-786); fun_WiredX =
-- resolution_table(Input0, Input1) (M:798-812).  Table index order follows
-- STD_ULOGIC = U X 0 1 Z W L H -, UX01 = U X 0 1 and STRENGTH = strn_X01 strn_X0H
-- strn_XL1 strn_X0Z strn_XZ1 strn_WLH strn_WLZ strn_WZH strn_W0H strn_WL1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_misc.all;
entity e2_audit_synopsys_misc_8 is
end entity;

architecture test of e2_audit_synopsys_misc_8 is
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
      report "e2_audit_synopsys_misc_8: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_8: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_8: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_8: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_8: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_8: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_8: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_8: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_8: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cb(got : boolean; exp : boolean; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_8: " & nm & " got " & boolean'image(got) & " expected " & boolean'image(exp) severity error;
    end if;
  end procedure;
  procedure ci(got : integer; exp : integer; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_8: " & nm & " got " & integer'image(got) & " expected " & integer'image(exp) severity error;
    end if;
  end procedure;
  function sym(x : std_ulogic) return character is
    constant t : string(1 to 9) := "UX01ZWLH-";
  begin
    return t(std_ulogic'pos(x) + 1);
  end function;
  procedure cs(got : std_ulogic; exp : std_ulogic; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_8: " & nm & " got " & sym(got) & " expected " & sym(exp) severity error;
    end if;
  end procedure;
begin
  process
  begin
    -- ---- fun_BUF3S (M:622-667): Enable = 0 drives Z, Enable = 1 drives Input through the strength column
    cs(fun_BUF3S('1', '1', strn_X01), '1', "BUF3S in=1 en=1 X01 (M:629)");
    cs(fun_BUF3S('0', '1', strn_X01), '0', "BUF3S in=0 en=1 X01");
    cs(fun_BUF3S('1', '1', strn_X0H), 'H', "BUF3S in=1 en=1 X0H (M:633)");
    cs(fun_BUF3S('0', '1', strn_XL1), 'L', "BUF3S in=0 en=1 XL1 (M:637)");
    cs(fun_BUF3S('1', '1', strn_X0Z), 'Z', "BUF3S in=1 en=1 X0Z (M:641)");
    cs(fun_BUF3S('0', '1', strn_XZ1), 'Z', "BUF3S in=0 en=1 XZ1 (M:645)");
    cs(fun_BUF3S('1', '1', strn_WLH), 'H', "BUF3S in=1 en=1 WLH (M:649)");
    cs(fun_BUF3S('X', '1', strn_WLH), 'W', "BUF3S in=X en=1 WLH: weak unknown (M:649)");
    cs(fun_BUF3S('X', '1', strn_X01), 'X', "BUF3S in=X en=1 X01 (M:629)");
    cs(fun_BUF3S('U', '1', strn_X01), 'U', "BUF3S in=U en=1");
    cs(fun_BUF3S('1', '1', strn_WLZ), 'Z', "BUF3S in=1 en=1 WLZ (M:653)");
    cs(fun_BUF3S('0', '1', strn_WZH), 'Z', "BUF3S in=0 en=1 WZH (M:657)");
    cs(fun_BUF3S('0', '1', strn_W0H), '0', "BUF3S in=0 en=1 W0H (M:661)");
    cs(fun_BUF3S('1', '1', strn_WL1), '1', "BUF3S in=1 en=1 WL1 (M:665)");
    cs(fun_BUF3S('1', '0', strn_X01), 'Z', "BUF3S en=0 -> Z (M:628)");
    cs(fun_BUF3S('X', '0', strn_WL1), 'Z', "BUF3S en=0 in=X -> Z (M:664)");
    cs(fun_BUF3S('1', 'X', strn_X01), 'X', "BUF3S en=X in=1 X01 (M:627)");
    cs(fun_BUF3S('1', 'X', strn_X0Z), 'Z', "BUF3S en=X in=1 X0Z (M:639)");
    cs(fun_BUF3S('1', 'X', strn_WLH), 'W', "BUF3S en=X in=1 WLH (M:647)");
    cs(fun_BUF3S('0', 'U', strn_X01), 'U', "BUF3S en=U (M:626)");
    cs(fun_BUF3S('1', 'U', strn_X0Z), 'Z', "BUF3S en=U in=1 X0Z (M:638)");
    -- ---- fun_BUF3SL: active-low enable (M:676-721): Enable = 1 drives Z, Enable = 0 drives Input
    cs(fun_BUF3SL('1', '0', strn_X01), '1', "BUF3SL in=1 en=0 X01 (M:682)");
    cs(fun_BUF3SL('0', '0', strn_X0H), '0', "BUF3SL in=0 en=0 X0H (M:686)");
    cs(fun_BUF3SL('1', '0', strn_X0H), 'H', "BUF3SL in=1 en=0 X0H");
    cs(fun_BUF3SL('0', '0', strn_XL1), 'L', "BUF3SL in=0 en=0 XL1 (M:690)");
    cs(fun_BUF3SL('0', '0', strn_XZ1), 'Z', "BUF3SL in=0 en=0 XZ1 (M:698)");
    cs(fun_BUF3SL('1', '0', strn_WLZ), 'Z', "BUF3SL in=1 en=0 WLZ (M:706)");
    cs(fun_BUF3SL('X', '0', strn_WLH), 'W', "BUF3SL in=X en=0 WLH (M:702)");
    cs(fun_BUF3SL('1', '1', strn_X01), 'Z', "BUF3SL en=1 -> Z (M:683)");
    cs(fun_BUF3SL('0', '1', strn_WL1), 'Z', "BUF3SL en=1 in=0 -> Z (M:719)");
    cs(fun_BUF3SL('0', 'X', strn_X01), 'X', "BUF3SL en=X in=0 (M:681)");
    cs(fun_BUF3SL('1', 'X', strn_X0Z), 'Z', "BUF3SL en=X in=1 X0Z (M:693)");
    cs(fun_BUF3SL('0', 'U', strn_X01), 'U', "BUF3SL en=U (M:680)");
    -- ---- fun_MUX2x1 (M:730-751): tbl_MUX2x1(Input1, Sel, Input0)
    cs(fun_MUX2x1('1', '0', '0'), '1', "MUX in0=1 in1=0 sel=0 -> in0 (M:744)");
    cs(fun_MUX2x1('1', '0', '1'), '0', "MUX in0=1 in1=0 sel=1 -> in1 (M:745)");
    cs(fun_MUX2x1('0', '1', '1'), '1', "MUX in0=0 in1=1 sel=1 (M:749)");
    cs(fun_MUX2x1('0', '1', '0'), '0', "MUX in0=0 in1=1 sel=0 (M:748)");
    cs(fun_MUX2x1('1', '1', 'U'), '1', "MUX in0=1 in1=1 sel=U: both agree (M:746)");
    cs(fun_MUX2x1('0', '0', 'X'), '0', "MUX in0=0 in1=0 sel=X: both agree (M:743)");
    cs(fun_MUX2x1('1', '0', 'X'), 'X', "MUX in0=1 in1=0 sel=X (M:743)");
    cs(fun_MUX2x1('X', '0', '0'), 'X', "MUX in0=X in1=0 sel=0 (M:744)");
    cs(fun_MUX2x1('U', '1', '1'), '1', "MUX in0=U in1=1 sel=1 (M:749)");
    cs(fun_MUX2x1('U', 'U', '0'), 'U', "MUX in0=U in1=U sel=0 (M:736)");
    cs(fun_MUX2x1('0', 'X', 'X'), 'X', "MUX in0=0 in1=X sel=X (M:739)");
    cs(fun_MUX2x1('1', 'X', '1'), 'X', "MUX in0=1 in1=X sel=1 (M:741)");
    cs(fun_MUX2x1('0', 'X', 'U'), 'U', "MUX in0=0 in1=X sel=U (M:738)");
    cs(fun_MUX2x1('1', 'U', 'U'), 'U', "MUX in0=1 in1=U sel=U (M:734-735)");
    -- ---- fun_MAJ23 (M:764-786): tbl_MAJ23(Input0, Input1, Input2)
    cs(fun_MAJ23('1', '1', '0'), '1', "MAJ 1,1,0 (M:783)");
    cs(fun_MAJ23('0', '0', '1'), '0', "MAJ 0,0,1 (M:778)");
    cs(fun_MAJ23('1', '0', '1'), '1', "MAJ 1,0,1 (M:782)");
    cs(fun_MAJ23('1', '0', '0'), '0', "MAJ 1,0,0 (M:782)");
    cs(fun_MAJ23('0', '1', '1'), '1', "MAJ 0,1,1 (M:779)");
    cs(fun_MAJ23('0', '1', '0'), '0', "MAJ 0,1,0 (M:779)");
    cs(fun_MAJ23('1', '1', 'X'), '1', "MAJ 1,1,X (M:783)");
    cs(fun_MAJ23('0', '0', 'X'), '0', "MAJ 0,0,X (M:778)");
    cs(fun_MAJ23('1', '0', 'X'), 'X', "MAJ 1,0,X (M:782)");
    cs(fun_MAJ23('0', 'X', '1'), 'X', "MAJ 0,X,1 (M:777)");
    cs(fun_MAJ23('0', 'X', '0'), '0', "MAJ 0,X,0 (M:777)");
    cs(fun_MAJ23('X', 'X', 'X'), 'X', "MAJ X,X,X (M:773)");
    cs(fun_MAJ23('U', '0', '1'), 'U', "MAJ U,0,1 (M:770)");
    cs(fun_MAJ23('U', '0', '0'), '0', "MAJ U,0,0 (M:770)");
    cs(fun_MAJ23('1', 'U', '1'), '1', "MAJ 1,U,1 (M:780)");
    cs(fun_MAJ23('1', 'U', '0'), 'U', "MAJ 1,U,0 (M:780)");
    cs(fun_MAJ23('U', 'U', 'U'), 'U', "MAJ U,U,U (M:768)");
    cs(fun_MAJ23('0', 'U', '0'), '0', "MAJ 0,U,0 (M:776)");
    -- ---- fun_WiredX (M:798-812): resolution_table(Input0, Input1)
    cs(fun_WiredX('0', '1'), 'X', "WiredX 0,1 (M:804)");
    cs(fun_WiredX('0', 'Z'), '0', "WiredX 0,Z (M:804)");
    cs(fun_WiredX('1', 'L'), '1', "WiredX 1,L (M:805)");
    cs(fun_WiredX('Z', 'H'), 'H', "WiredX Z,H (M:806)");
    cs(fun_WiredX('Z', 'Z'), 'Z', "WiredX Z,Z (M:806)");
    cs(fun_WiredX('Z', 'W'), 'W', "WiredX Z,W (M:806)");
    cs(fun_WiredX('W', 'Z'), 'W', "WiredX W,Z (M:807)");
    cs(fun_WiredX('L', 'H'), 'W', "WiredX L,H (M:808)");
    cs(fun_WiredX('H', 'L'), 'W', "WiredX H,L (M:809)");
    cs(fun_WiredX('H', 'Z'), 'H', "WiredX H,Z (M:809)");
    cs(fun_WiredX('L', 'Z'), 'L', "WiredX L,Z (M:808)");
    cs(fun_WiredX('-', '0'), 'X', "WiredX -,0 (M:810)");
    cs(fun_WiredX('0', '-'), 'X', "WiredX 0,- (M:804)");
    cs(fun_WiredX('U', '1'), 'U', "WiredX U,1 (M:802)");
    cs(fun_WiredX('X', '0'), 'X', "WiredX X,0 (M:803)");
    cs(fun_WiredX('0', '0'), '0', "WiredX 0,0");
    cs(fun_WiredX('1', '1'), '1', "WiredX 1,1");
    cs(fun_WiredX('L', 'L'), 'L', "WiredX L,L (M:808)");
    cs(fun_WiredX('H', 'H'), 'H', "WiredX H,H (M:809)");
    cs(fun_WiredX('W', 'W'), 'W', "WiredX W,W (M:807)");
    cs(fun_WiredX('0', 'L'), '0', "WiredX 0,L (M:804)");
    cs(fun_WiredX('1', 'H'), '1', "WiredX 1,H (M:805)");

    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_synopsys_arith_conversions ====
-- Synopsys IEEE.STD_LOGIC_ARITH CONV_UNSIGNED, CONV_SIGNED,
-- CONV_STD_LOGIC_VECTOR, EXT and SXT (package body): the extension is that of
-- the overload of ARG's type (SIGNED and INTEGER extend with the sign;
-- UNSIGNED, STD_ULOGIC and STD_LOGIC_VECTOR (EXT) with zeros; SXT with the
-- sign); a result is (SIZE-1 downto 0), null for SIZE <= 0; a metavalue in
-- ARG makes every element of the result 'X'; 'H' and 'L' read as '1', '0'.
-- CHANGED RESULT: CONV_SIGNED (UNSIGNED, n) zero extends (the projected
-- package sign extended); a SIZE below one is a null array (was an error).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_synopsys_arith_conversions is
end entity;

architecture tb of e2_synopsys_arith_conversions is
begin
    process
        variable u4 : unsigned(3 downto 0) := "1010";
        variable s4 : signed(3 downto 0) := "1010";
        variable v4 : std_logic_vector(3 downto 0) := "1010";
        variable hl : unsigned(3 downto 0) := "H0LH";
        variable x4 : unsigned(3 downto 0) := "10X0";
        variable u8 : unsigned(7 downto 0);
        variable s8 : signed(7 downto 0);
        variable w8 : std_logic_vector(7 downto 0);
        variable u2 : unsigned(1 downto 0);
        variable n : std_logic_vector(0 downto 1);
    begin
        -- INTEGER: two's complement of the value.
        u8 := conv_unsigned(-2, 8);
        assert std_logic_vector(u8) = "11111110" severity failure;
        s8 := conv_signed(-2, 8);
        assert std_logic_vector(s8) = "11111110" severity failure;
        w8 := conv_std_logic_vector(5, 8);
        assert w8 = "00000101" severity failure;
        -- UNSIGNED extends with zeros, also into SIGNED.
        s8 := conv_signed(u4, 8);
        assert std_logic_vector(s8) = "00001010" severity failure;
        u8 := conv_unsigned(u4, 8);
        assert std_logic_vector(u8) = "00001010" severity failure;
        w8 := conv_std_logic_vector(u4, 8);
        assert w8 = "00001010" severity failure;
        -- SIGNED extends with the sign, also into UNSIGNED.
        s8 := conv_signed(s4, 8);
        assert std_logic_vector(s8) = "11111010" severity failure;
        u8 := conv_unsigned(s4, 8);
        assert std_logic_vector(u8) = "11111010" severity failure;
        w8 := conv_std_logic_vector(s4, 8);
        assert w8 = "11111010" severity failure;
        -- Truncation keeps the low elements.
        u2 := conv_unsigned(u4, 2);
        assert std_logic_vector(u2) = "10" severity failure;
        -- STD_ULOGIC.
        u8 := conv_unsigned('1', 8);
        assert std_logic_vector(u8) = "00000001" severity failure;
        s8 := conv_signed('1', 8);
        assert std_logic_vector(s8) = "00000001" severity failure;
        u8 := conv_unsigned('X', 8);
        assert std_logic_vector(u8) = "XXXXXXXX" severity failure;
        -- EXT and SXT of a STD_LOGIC_VECTOR.
        w8 := ext(v4, 8);
        assert w8 = "00001010" severity failure;
        w8 := sxt(v4, 8);
        assert w8 = "11111010" severity failure;
        -- MAKE_BINARY: 'H' is '1', 'L' is '0'; a metavalue makes every
        -- element 'X'.
        w8 := conv_std_logic_vector(hl, 8);
        assert w8 = "00001001" severity failure;
        u8 := conv_unsigned(x4, 8);
        assert std_logic_vector(u8) = "XXXXXXXX" severity failure;
        -- A SIZE below one is a null array (SIZE-1 downto 0).
        n := ext(v4, 0);
        assert n'length = 0 severity failure;
        n := sxt(v4, -3);
        assert n'length = 0 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e2_synopsys_arith_mixed_operators ====
-- Synopsys IEEE.STD_LOGIC_ARITH declares the operators of UNSIGNED with
-- SIGNED and of either with INTEGER (package declaration; IEEE 1076-2019
-- 12.3, 12.5): the UNSIGNED operand converts to a SIGNED one element longer
-- (CONV_SIGNED), so the unsigned value stays nonnegative.
-- CHANGED RESULT: "signed < unsigned" was rejected with FSIM-ELAB-066.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_synopsys_arith_mixed_operators is
end entity;

architecture tb of e2_synopsys_arith_mixed_operators is
begin
    process
        variable u : unsigned(3 downto 0) := "1111";
        variable s : signed(3 downto 0) := "1111";
        variable r : signed(4 downto 0);
    begin
        -- u = 15, s = -1.
        assert s < u severity failure;
        assert u > s severity failure;
        assert s <= u severity failure;
        assert u >= s severity failure;
        assert not (u < s) severity failure;
        assert u /= s severity failure;
        assert not (u = s) severity failure;
        assert u = 15 severity failure;
        assert s = -1 severity failure;
        assert u > 14 severity failure;
        -- UNSIGNED + SIGNED is SIGNED of max (u'length + 1, s'length).
        r := u + s;
        assert r = 14 severity failure;
        r := s + u;
        assert r = 14 severity failure;
        r := u - s;
        assert r = 16 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e2_synopsys_conv_integer ====
-- Synopsys IEEE.STD_LOGIC_ARITH CONV_INTEGER (package body, as the owner
-- decided 11-21, bodies are the semantics): INTEGER passes through; UNSIGNED
-- reads its elements as an unsigned value, SIGNED as two's complement
-- ('1' and 'H' are 1, '0' and 'L' are 0, tbl_BINARY); a metavalue element is
-- converted to 0 with a warning.  CHANGED RESULT versus the projected
-- package: conv_integer (SIGNED slice of all ones) is -1, not 255.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_synopsys_conv_integer is
end entity;

architecture tb of e2_synopsys_conv_integer is
begin
    process
        variable s8 : signed(7 downto 0) := "11111111";
        variable v16 : std_logic_vector(15 downto 0) := "1111111111111111";
        variable u8 : unsigned(7 downto 0) := "00000101";
        variable hl : std_logic_vector(3 downto 0) := "H0LH";
        variable x4 : std_logic_vector(3 downto 0) := "1X01";
        variable i : integer;
    begin
        assert conv_integer(7) = 7 severity failure;
        assert conv_integer(-7) = -7 severity failure;
        assert conv_integer(u8) = 5 severity failure;
        assert conv_integer(s8) = -1 severity failure;
        assert conv_integer(signed(v16(7 downto 0))) = -1 severity failure;
        assert conv_integer(unsigned(v16(7 downto 0))) = 255 severity failure;
        assert conv_integer(unsigned(v16(14 downto 0))) = 32767
            severity failure;
        assert conv_integer(signed(v16)) = -1 severity failure;
        -- 'H' reads as '1', 'L' as '0'.
        assert conv_integer(unsigned(hl)) = 9 severity failure;
        -- STD_ULOGIC: SMALL_INT 0 or 1.
        assert conv_integer('1') = 1 severity failure;
        assert conv_integer('0') = 0 severity failure;
        assert conv_integer('H') = 1 severity failure;
        -- A metavalue element is 0 (the others keep their value): "1X01"
        -- reads as "1001" (body :2007-2032).
        i := conv_integer(unsigned(x4));
        assert i = 9 severity failure;
        i := conv_integer(signed'("X1111111"));
        assert i = 127 severity failure;
        -- Largest accepted lengths: UNSIGNED 31 elements, SIGNED 32.
        assert conv_integer(unsigned'("1111111111111111111111111111111"))
            = 2147483647 severity failure;
        assert conv_integer(signed'("10000000000000000000000000000000"))
            = integer'low severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e2_synopsys_shift_reduce ====
-- Synopsys IEEE.STD_LOGIC_ARITH SHL and SHR, and IEEE.STD_LOGIC_MISC
-- AND_REDUCE, NAND_REDUCE, OR_REDUCE, NOR_REDUCE, XOR_REDUCE and XNOR_REDUCE
-- (package bodies).  SHL fills with zeros, SHR of UNSIGNED with zeros and of
-- SIGNED with the sign element; the reductions of a null array are the
-- operator's identity.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;
use ieee.std_logic_misc.all;

entity e2_synopsys_shift_reduce is
end entity;

architecture tb of e2_synopsys_shift_reduce is
begin
    process
        variable u : unsigned(7 downto 0) := "10010110";
        variable s : signed(7 downto 0) := "10010110";
        variable count : unsigned(2 downto 0) := "011";
        variable ones : std_logic_vector(3 downto 0) := "1111";
        variable mixed : std_logic_vector(3 downto 0) := "1011";
        variable unknown : std_logic_vector(3 downto 0) := "11X1";
        variable nulls : std_logic_vector(0 downto 1);
    begin
        assert std_logic_vector(shl(u, count)) = "10110000" severity failure;
        assert std_logic_vector(shr(u, count)) = "00010010" severity failure;
        assert std_logic_vector(shl(s, count)) = "10110000" severity failure;
        assert std_logic_vector(shr(s, count)) = "11110010" severity failure;
        assert and_reduce(ones) = '1' severity failure;
        assert nand_reduce(ones) = '0' severity failure;
        assert or_reduce(mixed) = '1' severity failure;
        assert nor_reduce(mixed) = '0' severity failure;
        assert xor_reduce(mixed) = '1' severity failure;
        assert xnor_reduce(mixed) = '0' severity failure;
        assert and_reduce(unknown) = 'X' severity failure;
        assert and_reduce(nulls) = '1' severity failure;
        assert nand_reduce(nulls) = '0' severity failure;
        assert or_reduce(nulls) = '0' severity failure;
        assert nor_reduce(nulls) = '1' severity failure;
        assert xor_reduce(nulls) = '0' severity failure;
        assert xnor_reduce(nulls) = '1' severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e2_synopsys_signed_package ====
-- Synopsys IEEE.STD_LOGIC_SIGNED (package body): its operators, SHL, SHR and
-- CONV_INTEGER read a STD_LOGIC_VECTOR as SIGNED.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_signed.all;

entity e2_synopsys_signed_package is
end entity;

architecture tb of e2_synopsys_signed_package is
begin
    process
        variable a : std_logic_vector(7 downto 0) := "11111100";
        variable b : std_logic_vector(7 downto 0) := "00000010";
    begin
        assert conv_integer(a) = -4 severity failure;
        assert conv_integer(b) = 2 severity failure;
        assert conv_integer(a(7 downto 4)) = -1 severity failure;
        assert (a + b) = "11111110" severity failure;
        assert (a - b) = "11111010" severity failure;
        -- "*" returns L'length + R'length elements.
        assert (a * b) = "1111111111111000" severity failure;
        assert abs a = "00000100" severity failure;
        assert -b = "11111110" severity failure;
        assert a < b severity failure;
        assert a < 0 severity failure;
        assert shr(a, "00000010") = "11111111" severity failure;
        assert shl(a, "00000010") = "11110000" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e2_synopsys_unsigned_package ====
-- Synopsys IEEE.STD_LOGIC_UNSIGNED (package body): its operators, SHL, SHR
-- and CONV_INTEGER read a STD_LOGIC_VECTOR as UNSIGNED. MAKE_BINARY makes a
-- vector with a metavalue all 'X': it equals another such vector and no number.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_unsigned.all;

entity e2_synopsys_unsigned_package is
end entity;

architecture tb of e2_synopsys_unsigned_package is
    constant undefined : std_logic_vector(3 downto 0) := "UUUU";
    constant partly : std_logic_vector(3 downto 0) := "0X01";
    constant weak : std_logic_vector(3 downto 0) := "LHLH";
    signal branch : std_logic_vector(1 to 5) := "ZZZZZ";
begin
    c1 : if undefined = partly generate branch(1) <= '1'; end generate;
    c2 : if undefined /= partly generate branch(2) <= '1'; end generate;
    c3 : if partly = "0101" generate branch(3) <= '1'; end generate;
    c4 : if partly /= "0101" generate branch(4) <= '1'; end generate;
    c5 : if weak = "0101" generate branch(5) <= '1'; end generate;
    process
        variable a : std_logic_vector(7 downto 0) := "11111100";
        variable b : std_logic_vector(7 downto 0) := "00000010";
    begin
        assert conv_integer(a) = 252 severity failure;
        assert conv_integer(b) = 2 severity failure;
        assert (a + b) = "11111110" severity failure;
        assert (a - b) = "11111010" severity failure;
        assert a > b severity failure;
        assert not (a < 0) severity failure;
        assert shr(a, "00000010") = "00111111" severity failure;
        assert shl(a, "00000010") = "11110000" severity failure;
        wait for 1 ns;
        assert branch(1) = '1' and branch(2) = 'Z' and branch(3) = 'Z'
            and branch(4) = '1' and branch(5) = '1'
            report "generate: relations of metavalues" severity failure;
        assert undefined = partly and partly /= "0101"
            report "run time: relations of metavalues" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_textio_bitvector_93_20261013 ====
-- IEEE 1076-1993 14.3: BIT_VECTOR READ accepts only binary digits.
use std.textio.all;

entity vhdl_textio_bitvector_93_20261013 is
end entity;

architecture sim of vhdl_textio_bitvector_93_20261013 is
begin
  check : process is
    variable l : line;
    variable good : boolean;
    variable bits : bit_vector(1 to 4);
  begin
    write(l, string'("10_01tail"));
    read(l, bits, good);
    if good or l.all /= "_01tail" then
      report "FAIL" severity error;
    else
      report "PASS";
    end if;
    deallocate(l);
    wait;
  end process;
end architecture;


-- ==== vhdl_textio_side_1993_batch56 ====
-- IEEE 1076-1993 14.3: STD.TEXTIO declares SIDE with RIGHT and LEFT literals.
use std.textio.all;

entity vhdl_textio_side_1993_batch56 is
end entity;

architecture sim of vhdl_textio_side_1993_batch56 is
begin
  check : process is
    constant right_side : side := right;
    constant left_side : side := left;
  begin
    assert right_side = right
      report "TextIO RIGHT did not resolve as a SIDE literal"
      severity failure;
    assert left_side = left
      report "TextIO LEFT did not resolve as a SIDE literal"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_time_literals_and_scalar_types ====
-- IEEE 1076-2008 5.2.4.3: the resolution limit lets every TIME literal of
-- the design be represented (here 1500 ps outside any delay); 5.2.3:
-- integer type definitions declare distinct types; 10.9: case choices given
-- as ranges of the selector's subtype.
entity vhdl_time_literals_and_scalar_types is
end entity;

architecture sim of vhdl_time_literals_and_scalar_types is
  type small is range 0 to 15;
  type other_small is range 0 to 15;
  subtype window is integer range 20 to 45;
  constant step : time := 1500 ps;
begin
  process
    variable failures : natural := 0;
    variable a : small := 3;
    variable b : other_small := 4;
    variable w : window := 30;
    variable bucket : natural := 0;
  begin
    if step + step /= 3 ns then failures := failures + 1; end if;
    a := a + 2;
    b := other_small(a) * 2;
    if a /= 5 or b /= 10 then failures := failures + 1; end if;
    case w is
      when 20 to 29 => bucket := 1;
      when 30 to 39 => bucket := 2;
      when others => bucket := 3;
    end case;
    if bucket /= 2 then failures := failures + 1; end if;
    wait for step;
    if now /= 1500 ps then failures := failures + 1; end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_time_unit_names_batch58 ====
entity vhdl_time_unit_names_batch58 is end;
architecture test of vhdl_time_unit_names_batch58 is
begin
  process
  begin
    assert time'pos(fs) = 1 and ps = 1000 fs and ns = 1000 ps
      report "bare TIME units differ from equivalent physical literals"
      severity failure;
    assert time'image(fs) = "1 fs" and time'image(ps) = "1000 fs"
      report "bare TIME units use the wrong runtime scale" severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== vhdl_time_unit_names_coarse_batch58 ====
entity vhdl_time_unit_names_coarse_batch58 is end;
architecture test of vhdl_time_unit_names_coarse_batch58 is
  function shadowed_unit return integer is
    variable ps : integer := 7;
  begin
    return ps;
  end function;
begin
  process
  begin
    assert ps = 1 ps and ns = 1000 ps
      report "bare TIME units differ at a coarser project resolution"
      severity failure;
    assert time'image(ps) = "1000 fs" and shadowed_unit = 7
      report "TIME normalization changed an image or a shadowing declaration"
      severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== d8_type_definition_bounds ====
-- IEEE 1076-1993 3.1.2 / 1076-2019 5.2.3.1: the bounds of an integer type
-- definition need not be of one integer type; universal bounds (also with a
-- unary operator, 12.5) and `-1 to 1` index ranges (5.3.2.2) are typed
-- although user integer types are visible.
entity d8_type_definition_bounds is
end entity;

architecture test of d8_type_definition_bounds is
    type i1 is range 1 to 10;
    type i2 is range 11 to 20;
    constant v1 : i1 := 1;
    constant v2 : i2 := 20;
    type i5 is range v1 to v2;
    type current is range -2147483647 to +2147483647
        units
            na;
            ua = 1000 na;
        end units;
    type small is array (-1 to 1) of bit;
    type wide is array (0 to 2 ** 4 - 1) of bit;
    type arr is access bit_vector;
begin
    process
        variable s : small := (others => '0');
        variable w : wide := (others => '1');
        variable p : arr(0 to 3) := new bit_vector'("1111");
        variable k : i5 := i5'low;
    begin
        assert s'left = -1 and s'right = 1 and s'length = 3 severity failure;
        assert w'length = 16 severity failure;
        assert p(0 to 3) = "1111" severity failure;
        assert i5'pos(k) = 1 severity failure;
        assert ua = 1000 * na severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_typed_file_character_array_read_roundtrip_batch56 ====
-- Character-array typed-file images contain adjacent bytes with no field
-- separators between characters; each WRITE remains a separate file element.
entity typed_file_character_array_read_roundtrip_batch56 is
end entity;

architecture sim of typed_file_character_array_read_roundtrip_batch56 is
  type character_array is array (natural range <>) of character;
  type character_array_file is file of character_array;
begin
  test : process
    file output_file : character_array_file;
    file input_file : character_array_file;
    variable source_first : character_array(0 to 3) := ('1', 'a', '$', '+');
    variable source_second : character_array(1 to 3) := ('M', 'n', '?');
    variable actual_first : character_array(0 to 3);
    variable actual_second : character_array(1 to 3);
    variable length : natural;
  begin
    file_open(output_file, "typed-file-character-array.dat", write_mode);
    write(output_file, source_first);
    write(output_file, source_second);
    file_close(output_file);

    file_open(input_file, "typed-file-character-array.dat", read_mode);
    read(input_file, actual_first, length);
    assert length = 4
      report "first character-array typed-file length did not round-trip"
      severity failure;
    assert actual_first = source_first
      report "first character-array typed-file value did not round-trip"
      severity failure;

    read(input_file, actual_second, length);
    assert length = 3
      report "second character-array typed-file length did not round-trip"
      severity failure;
    assert actual_second = source_second
      report "second character-array typed-file value did not round-trip"
      severity failure;
    assert endfile(input_file)
      report "character-array typed file has an unexpected extra element"
      severity failure;

    file_close(input_file);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_typed_file_long_row_roundtrip_20261013 ====
-- The single typed-file element produces a row larger than the generic
-- SystemVerilog string limit while every serialized integer remains short.
entity typed_file_long_row_roundtrip is
end entity;

architecture sim of typed_file_long_row_roundtrip is
  type integer_vector is array (integer range <>) of integer;
  type vector_file is file of integer_vector;
  constant expected : integer_vector(0 to 699) := (others => 123456);
  signal passed : bit := '0';
begin
  test : process
    file output_file : vector_file;
    file input_file : vector_file;
    variable actual : integer_vector(0 to 699);
    variable element_count : natural;
  begin
    file_open(output_file, "typed-file-long-row.dat", write_mode);
    write(output_file, expected);
    file_close(output_file);

    file_open(input_file, "typed-file-long-row.dat", read_mode);
    read(input_file, actual, element_count);
    if element_count = expected'length
      and actual = expected and endfile(input_file) then
      passed <= '1';
      report "PASS";
    else
      report "FAIL: long typed-file row round trip" severity failure;
    end if;
    file_close(input_file);
    wait;
  end process;
end architecture;


-- ==== vhdl_typed_file_string_write_roundtrip_20261013 ====
-- A file of constrained STRING elements uses typed-file element records;
-- each WRITE must remain a separate readable element.
entity typed_file_string_write_roundtrip is
end entity;

architecture sim of typed_file_string_write_roundtrip is
  subtype fixed_string is string(1 to 3);
  type string_file is file of fixed_string;
  signal passed : bit := '0';
begin
  test : process
    file output_file : string_file;
    file input_file : string_file;
    variable actual : fixed_string;
  begin
    file_open(output_file, "typed-file-string.dat", write_mode);
    write(output_file, "abc");
    write(output_file, "xyz");
    file_close(output_file);

    file_open(input_file, "typed-file-string.dat", read_mode);
    read(input_file, actual);
    if actual = "abc" then
      read(input_file, actual);
      if actual = "xyz" and endfile(input_file) then
        passed <= '1';
        report "PASS";
      else
        report "FAIL: second typed string element" severity failure;
      end if;
    else
      report "FAIL: first typed string element" severity failure;
    end if;
    file_close(input_file);
    wait;
  end process;
end architecture;
