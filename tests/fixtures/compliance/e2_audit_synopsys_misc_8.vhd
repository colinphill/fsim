-- fsim: top=e2_audit_synopsys_misc_8(test) std=1993
-- SPDX-License-Identifier: Apache-2.0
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
