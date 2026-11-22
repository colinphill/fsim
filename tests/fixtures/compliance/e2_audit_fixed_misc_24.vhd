-- fsim: top=e2_audit_fixed_misc_24(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: find_leftmost / find_rightmost, Is_Negative,
-- std_match, to_01, to_X01, to_X01Z, to_UX01 and Is_X (body :1018-1069, :2041-2065, :3236-3328). Expected values are
-- derived from the body text cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_24 is
end entity;

architecture audit of e2_audit_fixed_misc_24 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c43_a : ufixed(3 downto -2) := "01XZ-U";
    variable c43_r : ufixed(3 downto -2);
    variable c43_v : std_ulogic_vector(5 downto 0);
    constant c44_a : ufixed(3 downto -2) := "01XZ-U";
    variable c44_r : ufixed(3 downto -2);
    variable c44_v : std_ulogic_vector(5 downto 0);
    constant c45_a : ufixed(3 downto -2) := "0L1H10";
    variable c45_r : ufixed(3 downto -2);
    variable c45_v : std_ulogic_vector(5 downto 0);
    constant c46_a : ufixed(3 downto -2) := "011010";
    variable c46_r : ufixed(3 downto -2);
    variable c46_v : std_ulogic_vector(5 downto 0);
    constant c47_a : ufixed(3 downto -2) := "01XZ-U";
    variable c47_r : ufixed(3 downto -2);
    variable c47_v : std_ulogic_vector(5 downto 0);
    constant c48_a : ufixed(3 downto -2) := "L1HZWU";
    variable c48_r : ufixed(3 downto -2);
    variable c48_v : std_ulogic_vector(5 downto 0);
    constant c49_a : ufixed(3 downto -2) := "01XZ-U";
    variable c49_r : ufixed(3 downto -2);
    variable c49_v : std_ulogic_vector(5 downto 0);
    constant c50_a : ufixed(3 downto -2) := "01XZ-U";
    variable c50_r : ufixed(3 downto -2);
    variable c50_v : std_ulogic_vector(5 downto 0);
    constant c51_a : sfixed(3 downto -2) := "01XZ-U";
    variable c51_r : sfixed(3 downto -2);
    variable c51_v : std_ulogic_vector(5 downto 0);
    constant c52_a : sfixed(3 downto -2) := "01XZ-U";
    variable c52_r : sfixed(3 downto -2);
    variable c52_v : std_ulogic_vector(5 downto 0);
    constant c53_a : sfixed(3 downto -2) := "0L1H10";
    variable c53_r : sfixed(3 downto -2);
    variable c53_v : std_ulogic_vector(5 downto 0);
    constant c54_a : sfixed(3 downto -2) := "011010";
    variable c54_r : sfixed(3 downto -2);
    variable c54_v : std_ulogic_vector(5 downto 0);
    constant c55_a : sfixed(3 downto -2) := "01XZ-U";
    variable c55_r : sfixed(3 downto -2);
    variable c55_v : std_ulogic_vector(5 downto 0);
    constant c56_a : sfixed(3 downto -2) := "L1HZWU";
    variable c56_r : sfixed(3 downto -2);
    variable c56_v : std_ulogic_vector(5 downto 0);
    constant c57_a : sfixed(3 downto -2) := "01XZ-U";
    variable c57_r : sfixed(3 downto -2);
    variable c57_v : std_ulogic_vector(5 downto 0);
    constant c58_a : sfixed(3 downto -2) := "01XZ-U";
    variable c58_r : sfixed(3 downto -2);
    variable c58_v : std_ulogic_vector(5 downto 0);
    constant c59_a : ufixed(3 downto -2) := "01X0Z1";
    variable c59_q : boolean;
    constant c60_a : ufixed(3 downto -2) := "011010";
    variable c60_q : boolean;
    constant c61_a : ufixed(3 downto -2) := "0H1L10";
    variable c61_q : boolean;
    constant c62_a : ufixed(3 downto -2) := "01-010";
    variable c62_q : boolean;
    constant c63_a : ufixed(3 downto -2) := "0U1010";
    variable c63_q : boolean;
    constant c64_a : ufixed(3 downto -2) := "0W1010";
    variable c64_q : boolean;
    constant c65_a : sfixed(3 downto -2) := "01X0Z1";
    variable c65_q : boolean;
    constant c66_a : sfixed(3 downto -2) := "011010";
    variable c66_q : boolean;
    constant c67_a : sfixed(3 downto -2) := "0H1L10";
    variable c67_q : boolean;
    constant c68_a : sfixed(3 downto -2) := "01-010";
    variable c68_q : boolean;
    constant c69_a : sfixed(3 downto -2) := "0U1010";
    variable c69_q : boolean;
    constant c70_a : sfixed(3 downto -2) := "0W1010";
    variable c70_q : boolean;
    procedure chk (got, want : boolean; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & boolean'image(got) severity error;
    end procedure;
    procedure chkv (got, want : std_ulogic_vector; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & to_string(got) & " want " & to_string(want) severity error;
    end procedure;
    procedure chki (got, want : integer; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & integer'image(got) severity error;
    end procedure;
    procedure chku (got, want : std_ulogic; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & std_ulogic'image(got) severity error;
    end procedure;
    procedure chks (got, want : string; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & got severity error;
    end procedure;
  begin
    -- case 43: to_01(a) on ufixed(3 downto -2)="01XZ-U" = "000000"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP); default XMAP 0
    c43_r := to_01(c43_a);
    c43_v(5) := c43_r(3); c43_v(4) := c43_r(2); c43_v(3) := c43_r(1); c43_v(2) := c43_r(0); c43_v(1) := c43_r(-1); c43_v(0) := c43_r(-2);
    chkv(c43_v, "000000", "case 43 ufixed to_01(01XZ-U)");
    -- case 44: to_01(a, '1') on ufixed(3 downto -2)="01XZ-U" = "111111"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP); XMAP 1
    c44_r := to_01(c44_a, '1');
    c44_v(5) := c44_r(3); c44_v(4) := c44_r(2); c44_v(3) := c44_r(1); c44_v(2) := c44_r(0); c44_v(1) := c44_r(-1); c44_v(0) := c44_r(-2);
    chkv(c44_v, "111111", "case 44 ufixed to_01(01XZ-U, '1')");
    -- case 45: to_01(a) on ufixed(3 downto -2)="0L1H10" = "001110"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP); L,H mapped to 0,1, no bad element
    c45_r := to_01(c45_a);
    c45_v(5) := c45_r(3); c45_v(4) := c45_r(2); c45_v(3) := c45_r(1); c45_v(2) := c45_r(0); c45_v(1) := c45_r(-1); c45_v(0) := c45_r(-2);
    chkv(c45_v, "001110", "case 45 ufixed to_01(0L1H10)");
    -- case 46: to_01(a) on ufixed(3 downto -2)="011010" = "011010"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP)
    c46_r := to_01(c46_a);
    c46_v(5) := c46_r(3); c46_v(4) := c46_r(2); c46_v(3) := c46_r(1); c46_v(2) := c46_r(0); c46_v(1) := c46_r(-1); c46_v(0) := c46_r(-2);
    chkv(c46_v, "011010", "case 46 ufixed to_01(011010)");
    -- case 47: to_x01(a) on ufixed(3 downto -2)="01XZ-U" = "01XXXX"
    -- body :3288-3300 to_X01 -> std_logic_1164 To_X01 (cvt_to_x01 :671-680): U X Z W - -> X, L -> 0, H -> 1
    c47_r := to_x01(c47_a);
    c47_v(5) := c47_r(3); c47_v(4) := c47_r(2); c47_v(3) := c47_r(1); c47_v(2) := c47_r(0); c47_v(1) := c47_r(-1); c47_v(0) := c47_r(-2);
    chkv(c47_v, "01XXXX", "case 47 ufixed to_x01(01XZ-U)");
    -- case 48: to_x01(a) on ufixed(3 downto -2)="L1HZWU" = "011XXX"
    -- body :3288-3300 to_X01; cvt_to_x01 :671-680
    c48_r := to_x01(c48_a);
    c48_v(5) := c48_r(3); c48_v(4) := c48_r(2); c48_v(3) := c48_r(1); c48_v(2) := c48_r(0); c48_v(1) := c48_r(-1); c48_v(0) := c48_r(-2);
    chkv(c48_v, "011XXX", "case 48 ufixed to_x01(L1HZWU)");
    -- case 49: to_x01z(a) on ufixed(3 downto -2)="01XZ-U" = "01XZXX"
    -- body :3302-3314 to_X01Z; cvt_to_x01z :694-703: Z stays Z
    c49_r := to_x01z(c49_a);
    c49_v(5) := c49_r(3); c49_v(4) := c49_r(2); c49_v(3) := c49_r(1); c49_v(2) := c49_r(0); c49_v(1) := c49_r(-1); c49_v(0) := c49_r(-2);
    chkv(c49_v, "01XZXX", "case 49 ufixed to_x01z(01XZ-U)");
    -- case 50: to_ux01(a) on ufixed(3 downto -2)="01XZ-U" = "01XXXU"
    -- body :3316-3328 to_UX01; cvt_to_ux01 :717-726: U stays U
    c50_r := to_ux01(c50_a);
    c50_v(5) := c50_r(3); c50_v(4) := c50_r(2); c50_v(3) := c50_r(1); c50_v(2) := c50_r(0); c50_v(1) := c50_r(-1); c50_v(0) := c50_r(-2);
    chkv(c50_v, "01XXXU", "case 50 ufixed to_ux01(01XZ-U)");
    -- case 51: to_01(a) on sfixed(3 downto -2)="01XZ-U" = "000000"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP); default XMAP 0
    c51_r := to_01(c51_a);
    c51_v(5) := c51_r(3); c51_v(4) := c51_r(2); c51_v(3) := c51_r(1); c51_v(2) := c51_r(0); c51_v(1) := c51_r(-1); c51_v(0) := c51_r(-2);
    chkv(c51_v, "000000", "case 51 sfixed to_01(01XZ-U)");
    -- case 52: to_01(a, '1') on sfixed(3 downto -2)="01XZ-U" = "111111"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP); XMAP 1
    c52_r := to_01(c52_a, '1');
    c52_v(5) := c52_r(3); c52_v(4) := c52_r(2); c52_v(3) := c52_r(1); c52_v(2) := c52_r(0); c52_v(1) := c52_r(-1); c52_v(0) := c52_r(-2);
    chkv(c52_v, "111111", "case 52 sfixed to_01(01XZ-U, '1')");
    -- case 53: to_01(a) on sfixed(3 downto -2)="0L1H10" = "001110"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP); L,H mapped to 0,1, no bad element
    c53_r := to_01(c53_a);
    c53_v(5) := c53_r(3); c53_v(4) := c53_r(2); c53_v(3) := c53_r(1); c53_v(2) := c53_r(0); c53_v(1) := c53_r(-1); c53_v(0) := c53_r(-2);
    chkv(c53_v, "001110", "case 53 sfixed to_01(0L1H10)");
    -- case 54: to_01(a) on sfixed(3 downto -2)="011010" = "011010"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP)
    c54_r := to_01(c54_a);
    c54_v(5) := c54_r(3); c54_v(4) := c54_r(2); c54_v(3) := c54_r(1); c54_v(2) := c54_r(0); c54_v(1) := c54_r(-1); c54_v(0) := c54_r(-2);
    chkv(c54_v, "011010", "case 54 sfixed to_01(011010)");
    -- case 55: to_x01(a) on sfixed(3 downto -2)="01XZ-U" = "01XXXX"
    -- body :3288-3300 to_X01 -> std_logic_1164 To_X01 (cvt_to_x01 :671-680): U X Z W - -> X, L -> 0, H -> 1
    c55_r := to_x01(c55_a);
    c55_v(5) := c55_r(3); c55_v(4) := c55_r(2); c55_v(3) := c55_r(1); c55_v(2) := c55_r(0); c55_v(1) := c55_r(-1); c55_v(0) := c55_r(-2);
    chkv(c55_v, "01XXXX", "case 55 sfixed to_x01(01XZ-U)");
    -- case 56: to_x01(a) on sfixed(3 downto -2)="L1HZWU" = "011XXX"
    -- body :3288-3300 to_X01; cvt_to_x01 :671-680
    c56_r := to_x01(c56_a);
    c56_v(5) := c56_r(3); c56_v(4) := c56_r(2); c56_v(3) := c56_r(1); c56_v(2) := c56_r(0); c56_v(1) := c56_r(-1); c56_v(0) := c56_r(-2);
    chkv(c56_v, "011XXX", "case 56 sfixed to_x01(L1HZWU)");
    -- case 57: to_x01z(a) on sfixed(3 downto -2)="01XZ-U" = "01XZXX"
    -- body :3302-3314 to_X01Z; cvt_to_x01z :694-703: Z stays Z
    c57_r := to_x01z(c57_a);
    c57_v(5) := c57_r(3); c57_v(4) := c57_r(2); c57_v(3) := c57_r(1); c57_v(2) := c57_r(0); c57_v(1) := c57_r(-1); c57_v(0) := c57_r(-2);
    chkv(c57_v, "01XZXX", "case 57 sfixed to_x01z(01XZ-U)");
    -- case 58: to_ux01(a) on sfixed(3 downto -2)="01XZ-U" = "01XXXU"
    -- body :3316-3328 to_UX01; cvt_to_ux01 :717-726: U stays U
    c58_r := to_ux01(c58_a);
    c58_v(5) := c58_r(3); c58_v(4) := c58_r(2); c58_v(3) := c58_r(1); c58_v(2) := c58_r(0); c58_v(1) := c58_r(-1); c58_v(0) := c58_r(-2);
    chkv(c58_v, "01XXXU", "case 58 sfixed to_ux01(01XZ-U)");
    -- case 59: is_x({a}) a=ufixed(3 downto -2)"01X0Z1" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c59_q := is_x(c59_a);
    chk(c59_q, true, "case 59 ufixed is_x(01X0Z1)");
    -- case 60: is_x({a}) a=ufixed(3 downto -2)"011010" = False
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c60_q := is_x(c60_a);
    chk(c60_q, false, "case 60 ufixed is_x(011010)");
    -- case 61: is_x({a}) a=ufixed(3 downto -2)"0H1L10" = False
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c61_q := is_x(c61_a);
    chk(c61_q, false, "case 61 ufixed is_x(0H1L10)");
    -- case 62: is_x({a}) a=ufixed(3 downto -2)"01-010" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c62_q := is_x(c62_a);
    chk(c62_q, true, "case 62 ufixed is_x(01-010)");
    -- case 63: is_x({a}) a=ufixed(3 downto -2)"0U1010" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c63_q := is_x(c63_a);
    chk(c63_q, true, "case 63 ufixed is_x(0U1010)");
    -- case 64: is_x({a}) a=ufixed(3 downto -2)"0W1010" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c64_q := is_x(c64_a);
    chk(c64_q, true, "case 64 ufixed is_x(0W1010)");
    -- case 65: is_x({a}) a=sfixed(3 downto -2)"01X0Z1" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c65_q := is_x(c65_a);
    chk(c65_q, true, "case 65 sfixed is_x(01X0Z1)");
    -- case 66: is_x({a}) a=sfixed(3 downto -2)"011010" = False
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c66_q := is_x(c66_a);
    chk(c66_q, false, "case 66 sfixed is_x(011010)");
    -- case 67: is_x({a}) a=sfixed(3 downto -2)"0H1L10" = False
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c67_q := is_x(c67_a);
    chk(c67_q, false, "case 67 sfixed is_x(0H1L10)");
    -- case 68: is_x({a}) a=sfixed(3 downto -2)"01-010" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c68_q := is_x(c68_a);
    chk(c68_q, true, "case 68 sfixed is_x(01-010)");
    -- case 69: is_x({a}) a=sfixed(3 downto -2)"0U1010" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c69_q := is_x(c69_a);
    chk(c69_q, true, "case 69 sfixed is_x(0U1010)");
    -- case 70: is_x({a}) a=sfixed(3 downto -2)"0W1010" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c70_q := is_x(c70_a);
    chk(c70_q, true, "case 70 sfixed is_x(0W1010)");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
