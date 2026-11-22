-- fsim: top=e2_audit_synopsys_arith_2(t) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys STD_LOGIC_ARITH "-" (third_party/synopsys-ieee/std_logic_arith.vhdl, the body is the definition):
-- every overload (UNSIGNED/SIGNED/INTEGER/STD_ULOGIC operands, UNSIGNED/SIGNED/STD_LOGIC_VECTOR result), ordinary values, wrap, H/L, metavalues.
-- Expected values: operands convert with CONV_UNSIGNED/CONV_SIGNED (:2093-2260) to the length of the overload, then minus/unsigned_minus (:489-570).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_2 is end entity;

architecture t of e2_audit_synopsys_arith_2 is
  constant cS_00011 : signed(4 downto 0) := "00011";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0011_a : signed(0 to 3) := "0011";
  constant cS_0Z10 : signed(3 downto 0) := "0Z10";
  constant cS_110 : signed(2 downto 0) := "110";
  constant cS_110_a : signed(0 to 2) := "110";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_H0L1 : signed(3 downto 0) := "H0L1";
  constant cU_0011 : unsigned(3 downto 0) := "0011";
  constant cU_0011_a : unsigned(0 to 3) := "0011";
  constant cU_01111 : unsigned(4 downto 0) := "01111";
  constant cU_01X0 : unsigned(3 downto 0) := "01X0";
  constant cU_101 : unsigned(2 downto 0) := "101";
  constant cU_101_a : unsigned(0 to 2) := "101";
  constant cU_1111 : unsigned(3 downto 0) := "1111";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant lut : string(1 to 9) := "UX01ZWLH-";
  function img(x : std_logic_vector) return string is
    variable r : string(1 to x'length); variable k : integer := 1;
  begin
    for i in x'range loop r(k) := lut(std_logic'pos(x(i)) + 1); k := k + 1; end loop;
    return r;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure chk(got : std_logic_vector; want : string; name : string) is
    begin
      assert img(got) = want report name & " got " & img(got) & " want " & want severity error;
      if img(got) /= want then ok := false; end if;
    end procedure;
    procedure chkb(got : boolean; want : boolean; name : string) is
    begin
      assert got = want report name & " got " & boolean'image(got) severity error;
      if got /= want then ok := false; end if;
    end procedure;
    variable r_s3 : signed(2 downto 0);
    variable r_s4 : signed(3 downto 0);
    variable r_s5 : signed(4 downto 0);
    variable r_u3 : unsigned(2 downto 0);
    variable r_u4 : unsigned(3 downto 0);
    variable r_u5 : unsigned(4 downto 0);
    variable r_v3 : std_logic_vector(2 downto 0);
    variable r_v4 : std_logic_vector(3 downto 0);
    variable r_v5 : std_logic_vector(4 downto 0);
  begin
    r_u4 := cU_0011_a - cU_0011; chk(std_logic_vector(r_u4), "0000", "- UU aligned0");  -- :927 len=4 conv 0011,0011 -> 0000
    r_u4 := cU_1111 - cU_1111; chk(std_logic_vector(r_u4), "0000", "- UU aligned1");  -- :927 len=4 conv 1111,1111 -> 0000
    r_u3 := cU_101 - cU_101; chk(std_logic_vector(r_u3), "000", "- UU aligned2");  -- :927 len=3 conv 101,101 -> 000
    r_u4 := cU_0011 - cU_1111; chk(std_logic_vector(r_u4), "0100", "- UU shift0");  -- :927 len=4 conv 0011,1111 -> 0100
    r_u4 := cU_1111 - cU_101_a; chk(std_logic_vector(r_u4), "1010", "- UU shift1");  -- :927 len=4 conv 1111,0101 -> 1010
    r_u5 := cU_101_a - cU_01111; chk(std_logic_vector(r_u5), "10110", "- UU shift2");  -- :927 len=5 conv 00101,01111 -> 10110
    r_u4 := cU_H0L1 - cU_0011; chk(std_logic_vector(r_u4), "0110", "- UU H/L");  -- :927 len=4 conv 1001,0011 -> 0110
    r_u4 := cU_01X0 - cU_1111; chk(std_logic_vector(r_u4), "XXXX", "- UU meta-left");  -- :927 len=4 conv XXXX,1111 -> XXXX
    r_u4 := cU_1111 - cU_01X0; chk(std_logic_vector(r_u4), "XXXX", "- UU meta-right");  -- :927 len=4 conv 1111,XXXX -> XXXX
    r_v4 := cU_0011_a - cU_0011; chk(r_v4, "0000", "- UU>V aligned0");  -- :1053 len=4 conv 0011,0011 -> 0000
    r_v4 := cU_1111 - cU_1111; chk(r_v4, "0000", "- UU>V aligned1");  -- :1053 len=4 conv 1111,1111 -> 0000
    r_v3 := cU_101 - cU_101; chk(r_v3, "000", "- UU>V aligned2");  -- :1053 len=3 conv 101,101 -> 000
    r_v4 := cU_0011 - cU_1111; chk(r_v4, "0100", "- UU>V shift0");  -- :1053 len=4 conv 0011,1111 -> 0100
    r_v4 := cU_1111 - cU_101_a; chk(r_v4, "1010", "- UU>V shift1");  -- :1053 len=4 conv 1111,0101 -> 1010
    r_v5 := cU_101_a - cU_01111; chk(r_v5, "10110", "- UU>V shift2");  -- :1053 len=5 conv 00101,01111 -> 10110
    r_v4 := cU_H0L1 - cU_0011; chk(r_v4, "0110", "- UU>V H/L");  -- :1053 len=4 conv 1001,0011 -> 0110
    r_v4 := cU_01X0 - cU_1111; chk(r_v4, "XXXX", "- UU>V meta-left");  -- :1053 len=4 conv XXXX,1111 -> XXXX
    r_v4 := cU_1111 - cU_01X0; chk(r_v4, "XXXX", "- UU>V meta-right");  -- :1053 len=4 conv 1111,XXXX -> XXXX
    r_s4 := cS_0011_a - cS_0011; chk(std_logic_vector(r_s4), "0000", "- SS aligned0");  -- :937 len=4 conv 0011,0011 -> 0000
    r_s4 := cS_1111 - cS_1111; chk(std_logic_vector(r_s4), "0000", "- SS aligned1");  -- :937 len=4 conv 1111,1111 -> 0000
    r_s3 := cS_110 - cS_110; chk(std_logic_vector(r_s3), "000", "- SS aligned2");  -- :937 len=3 conv 110,110 -> 000
    r_s4 := cS_0011 - cS_1111; chk(std_logic_vector(r_s4), "0100", "- SS shift0");  -- :937 len=4 conv 0011,1111 -> 0100
    r_s4 := cS_1111 - cS_110_a; chk(std_logic_vector(r_s4), "0001", "- SS shift1");  -- :937 len=4 conv 1111,1110 -> 0001
    r_s5 := cS_110_a - cS_00011; chk(std_logic_vector(r_s5), "11011", "- SS shift2");  -- :937 len=5 conv 11110,00011 -> 11011
    r_s4 := cS_H0L1 - cS_0011; chk(std_logic_vector(r_s4), "0110", "- SS H/L");  -- :937 len=4 conv 1001,0011 -> 0110
    r_s4 := cS_0Z10 - cS_1111; chk(std_logic_vector(r_s4), "XXXX", "- SS meta-left");  -- :937 len=4 conv XXXX,1111 -> XXXX
    r_s4 := cS_1111 - cS_0Z10; chk(std_logic_vector(r_s4), "XXXX", "- SS meta-right");  -- :937 len=4 conv 1111,XXXX -> XXXX
    r_v4 := cS_0011_a - cS_0011; chk(r_v4, "0000", "- SS>V aligned0");  -- :1064 len=4 conv 0011,0011 -> 0000
    r_v4 := cS_1111 - cS_1111; chk(r_v4, "0000", "- SS>V aligned1");  -- :1064 len=4 conv 1111,1111 -> 0000
    r_v3 := cS_110 - cS_110; chk(r_v3, "000", "- SS>V aligned2");  -- :1064 len=3 conv 110,110 -> 000
    r_v4 := cS_0011 - cS_1111; chk(r_v4, "0100", "- SS>V shift0");  -- :1064 len=4 conv 0011,1111 -> 0100
    r_v4 := cS_1111 - cS_110_a; chk(r_v4, "0001", "- SS>V shift1");  -- :1064 len=4 conv 1111,1110 -> 0001
    r_v5 := cS_110_a - cS_00011; chk(r_v5, "11011", "- SS>V shift2");  -- :1064 len=5 conv 11110,00011 -> 11011
    r_v4 := cS_H0L1 - cS_0011; chk(r_v4, "0110", "- SS>V H/L");  -- :1064 len=4 conv 1001,0011 -> 0110
    r_v4 := cS_0Z10 - cS_1111; chk(r_v4, "XXXX", "- SS>V meta-left");  -- :1064 len=4 conv XXXX,1111 -> XXXX
    r_v4 := cS_1111 - cS_0Z10; chk(r_v4, "XXXX", "- SS>V meta-right");  -- :1064 len=4 conv 1111,XXXX -> XXXX
    r_u4 := cU_0011_a - 3; chk(std_logic_vector(r_u4), "0000", "- UI aligned0");  -- :967 len=5 conv 00011,00011 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_1111 - (-1); chk(std_logic_vector(r_u4), "0000", "- UI aligned1");  -- :967 len=5 conv 01111,11111 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := cU_101 - 5; chk(std_logic_vector(r_u3), "000", "- UI aligned2");  -- :967 len=4 conv 0101,0101 -> 000 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := cU_0011 - (-1); chk(std_logic_vector(r_u4), "0100", "- UI shift0");  -- :967 len=5 conv 00011,11111 -> 0100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_1111 - 5; chk(std_logic_vector(r_u4), "1010", "- UI shift1");  -- :967 len=5 conv 01111,00101 -> 1010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := cU_101_a - 6; chk(std_logic_vector(r_u3), "111", "- UI shift2");  -- :967 len=4 conv 0101,0110 -> 111 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := cU_H0L1 - 3; chk(std_logic_vector(r_u4), "0110", "- UI H/L");  -- :967 len=5 conv 01001,00011 -> 0110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_01X0 - (-1); chk(std_logic_vector(r_u4), "XXXX", "- UI meta-left");  -- :967 len=5 conv XXXXX,11111 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_0011_a - 3; chk(r_v4, "0000", "- UI>V aligned0");  -- :1097 len=5 conv 00011,00011 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_1111 - (-1); chk(r_v4, "0000", "- UI>V aligned1");  -- :1097 len=5 conv 01111,11111 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := cU_101 - 5; chk(r_v3, "000", "- UI>V aligned2");  -- :1097 len=4 conv 0101,0101 -> 000 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := cU_0011 - (-1); chk(r_v4, "0100", "- UI>V shift0");  -- :1097 len=5 conv 00011,11111 -> 0100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_1111 - 5; chk(r_v4, "1010", "- UI>V shift1");  -- :1097 len=5 conv 01111,00101 -> 1010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := cU_101_a - 6; chk(r_v3, "111", "- UI>V shift2");  -- :1097 len=4 conv 0101,0110 -> 111 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := cU_H0L1 - 3; chk(r_v4, "0110", "- UI>V H/L");  -- :1097 len=5 conv 01001,00011 -> 0110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_01X0 - (-1); chk(r_v4, "XXXX", "- UI>V meta-left");  -- :1097 len=5 conv XXXXX,11111 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := 3 - cU_0011; chk(std_logic_vector(r_u4), "0000", "- IU aligned0");  -- :978 len=5 conv 00011,00011 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := (-1) - cU_1111; chk(std_logic_vector(r_u4), "0000", "- IU aligned1");  -- :978 len=5 conv 11111,01111 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := 5 - cU_101; chk(std_logic_vector(r_u3), "000", "- IU aligned2");  -- :978 len=4 conv 0101,0101 -> 000 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := 3 - cU_1111; chk(std_logic_vector(r_u4), "0100", "- IU shift0");  -- :978 len=5 conv 00011,01111 -> 0100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := (-1) - cU_101_a; chk(std_logic_vector(r_u3), "010", "- IU shift1");  -- :978 len=4 conv 1111,0101 -> 010 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u5 := 5 - cU_01111; chk(std_logic_vector(r_u5), "10110", "- IU shift2");  -- :978 len=6 conv 000101,001111 -> 10110 (CONV_UNSIGNED(.,len-1) keeps the low 5)
    r_u4 := 100 - cU_0011; chk(std_logic_vector(r_u4), "0001", "- IU H/L");  -- :978 len=5 conv 00100,00011 -> 0001 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := (-1) - cU_01X0; chk(std_logic_vector(r_u4), "XXXX", "- IU meta-right");  -- :978 len=5 conv 11111,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := 3 - cU_0011; chk(r_v4, "0000", "- IU>V aligned0");  -- :1108 len=5 conv 00011,00011 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := (-1) - cU_1111; chk(r_v4, "0000", "- IU>V aligned1");  -- :1108 len=5 conv 11111,01111 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := 5 - cU_101; chk(r_v3, "000", "- IU>V aligned2");  -- :1108 len=4 conv 0101,0101 -> 000 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := 3 - cU_1111; chk(r_v4, "0100", "- IU>V shift0");  -- :1108 len=5 conv 00011,01111 -> 0100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := (-1) - cU_101_a; chk(r_v3, "010", "- IU>V shift1");  -- :1108 len=4 conv 1111,0101 -> 010 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v5 := 5 - cU_01111; chk(r_v5, "10110", "- IU>V shift2");  -- :1108 len=6 conv 000101,001111 -> 10110 (CONV_UNSIGNED(.,len-1) keeps the low 5)
    r_v4 := 100 - cU_0011; chk(r_v4, "0001", "- IU>V H/L");  -- :1108 len=5 conv 00100,00011 -> 0001 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := (-1) - cU_01X0; chk(r_v4, "XXXX", "- IU>V meta-right");  -- :1108 len=5 conv 11111,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_s4 := cS_0011_a - 3; chk(std_logic_vector(r_s4), "0000", "- SI aligned0");  -- :989 len=4 conv 0011,0011 -> 0000
    r_s4 := cS_1111 - (-1); chk(std_logic_vector(r_s4), "0000", "- SI aligned1");  -- :989 len=4 conv 1111,1111 -> 0000
    r_s3 := cS_110 - 5; chk(std_logic_vector(r_s3), "001", "- SI aligned2");  -- :989 len=3 conv 110,101 -> 001
    r_s4 := cS_0011 - (-1); chk(std_logic_vector(r_s4), "0100", "- SI shift0");  -- :989 len=4 conv 0011,1111 -> 0100
    r_s4 := cS_1111 - 5; chk(std_logic_vector(r_s4), "1010", "- SI shift1");  -- :989 len=4 conv 1111,0101 -> 1010
    r_s3 := cS_110_a - 6; chk(std_logic_vector(r_s3), "000", "- SI shift2");  -- :989 len=3 conv 110,110 -> 000
    r_s4 := cS_H0L1 - 3; chk(std_logic_vector(r_s4), "0110", "- SI H/L");  -- :989 len=4 conv 1001,0011 -> 0110
    r_s4 := cS_0Z10 - (-1); chk(std_logic_vector(r_s4), "XXXX", "- SI meta-left");  -- :989 len=4 conv XXXX,1111 -> XXXX
    r_v4 := cS_0011_a - 3; chk(r_v4, "0000", "- SI>V aligned0");  -- :1119 len=4 conv 0011,0011 -> 0000
    r_v4 := cS_1111 - (-1); chk(r_v4, "0000", "- SI>V aligned1");  -- :1119 len=4 conv 1111,1111 -> 0000
    r_v3 := cS_110 - 5; chk(r_v3, "001", "- SI>V aligned2");  -- :1119 len=3 conv 110,101 -> 001
    r_v4 := cS_0011 - (-1); chk(r_v4, "0100", "- SI>V shift0");  -- :1119 len=4 conv 0011,1111 -> 0100
    r_v4 := cS_1111 - 5; chk(r_v4, "1010", "- SI>V shift1");  -- :1119 len=4 conv 1111,0101 -> 1010
    r_v3 := cS_110_a - 6; chk(r_v3, "000", "- SI>V shift2");  -- :1119 len=3 conv 110,110 -> 000
    r_v4 := cS_H0L1 - 3; chk(r_v4, "0110", "- SI>V H/L");  -- :1119 len=4 conv 1001,0011 -> 0110
    r_v4 := cS_0Z10 - (-1); chk(r_v4, "XXXX", "- SI>V meta-left");  -- :1119 len=4 conv XXXX,1111 -> XXXX
    r_s4 := 3 - cS_0011; chk(std_logic_vector(r_s4), "0000", "- IS aligned0");  -- :999 len=4 conv 0011,0011 -> 0000
    r_s4 := (-1) - cS_1111; chk(std_logic_vector(r_s4), "0000", "- IS aligned1");  -- :999 len=4 conv 1111,1111 -> 0000
    r_s3 := 5 - cS_110; chk(std_logic_vector(r_s3), "111", "- IS aligned2");  -- :999 len=3 conv 101,110 -> 111
    r_s4 := 3 - cS_1111; chk(std_logic_vector(r_s4), "0100", "- IS shift0");  -- :999 len=4 conv 0011,1111 -> 0100
    r_s3 := (-1) - cS_110_a; chk(std_logic_vector(r_s3), "001", "- IS shift1");  -- :999 len=3 conv 111,110 -> 001
    r_s5 := 5 - cS_00011; chk(std_logic_vector(r_s5), "00010", "- IS shift2");  -- :999 len=5 conv 00101,00011 -> 00010
    r_s4 := 100 - cS_0011; chk(std_logic_vector(r_s4), "0001", "- IS H/L");  -- :999 len=4 conv 0100,0011 -> 0001
    r_s4 := (-1) - cS_0Z10; chk(std_logic_vector(r_s4), "XXXX", "- IS meta-right");  -- :999 len=4 conv 1111,XXXX -> XXXX
    r_v4 := 3 - cS_0011; chk(r_v4, "0000", "- IS>V aligned0");  -- :1130 len=4 conv 0011,0011 -> 0000
    r_v4 := (-1) - cS_1111; chk(r_v4, "0000", "- IS>V aligned1");  -- :1130 len=4 conv 1111,1111 -> 0000
    r_v3 := 5 - cS_110; chk(r_v3, "111", "- IS>V aligned2");  -- :1130 len=3 conv 101,110 -> 111
    r_v4 := 3 - cS_1111; chk(r_v4, "0100", "- IS>V shift0");  -- :1130 len=4 conv 0011,1111 -> 0100
    r_v3 := (-1) - cS_110_a; chk(r_v3, "001", "- IS>V shift1");  -- :1130 len=3 conv 111,110 -> 001
    r_v5 := 5 - cS_00011; chk(r_v5, "00010", "- IS>V shift2");  -- :1130 len=5 conv 00101,00011 -> 00010
    r_v4 := 100 - cS_0011; chk(r_v4, "0001", "- IS>V H/L");  -- :1130 len=4 conv 0100,0011 -> 0001
    r_v4 := (-1) - cS_0Z10; chk(r_v4, "XXXX", "- IS>V meta-right");  -- :1130 len=4 conv 1111,XXXX -> XXXX
    r_u4 := cU_0011_a - '1'; chk(std_logic_vector(r_u4), "0010", "- UB aligned0");  -- :1009 len=5 conv 00011,00001 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_1111 - '0'; chk(std_logic_vector(r_u4), "1111", "- UB aligned1");  -- :1009 len=5 conv 01111,00000 -> 1111 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := cU_101 - 'H'; chk(std_logic_vector(r_u3), "100", "- UB aligned2");  -- :1009 len=4 conv 0101,0001 -> 100 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := cU_0011 - '0'; chk(std_logic_vector(r_u4), "0011", "- UB shift0");  -- :1009 len=5 conv 00011,00000 -> 0011 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_1111 - 'H'; chk(std_logic_vector(r_u4), "1110", "- UB shift1");  -- :1009 len=5 conv 01111,00001 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := cU_101_a - 'L'; chk(std_logic_vector(r_u3), "101", "- UB shift2");  -- :1009 len=4 conv 0101,0000 -> 101 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := cU_H0L1 - '1'; chk(std_logic_vector(r_u4), "1000", "- UB H/L");  -- :1009 len=5 conv 01001,00001 -> 1000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_01X0 - '0'; chk(std_logic_vector(r_u4), "XXXX", "- UB meta-left");  -- :1009 len=5 conv XXXXX,00000 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_1111 - 'W'; chk(std_logic_vector(r_u4), "XXXX", "- UB meta-right");  -- :1009 len=5 conv 01111,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_0011_a - '1'; chk(r_v4, "0010", "- UB>V aligned0");  -- :1141 len=5 conv 00011,00001 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_1111 - '0'; chk(r_v4, "1111", "- UB>V aligned1");  -- :1141 len=5 conv 01111,00000 -> 1111 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := cU_101 - 'H'; chk(r_v3, "100", "- UB>V aligned2");  -- :1141 len=4 conv 0101,0001 -> 100 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := cU_0011 - '0'; chk(r_v4, "0011", "- UB>V shift0");  -- :1141 len=5 conv 00011,00000 -> 0011 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_1111 - 'H'; chk(r_v4, "1110", "- UB>V shift1");  -- :1141 len=5 conv 01111,00001 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := cU_101_a - 'L'; chk(r_v3, "101", "- UB>V shift2");  -- :1141 len=4 conv 0101,0000 -> 101 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := cU_H0L1 - '1'; chk(r_v4, "1000", "- UB>V H/L");  -- :1141 len=5 conv 01001,00001 -> 1000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_01X0 - '0'; chk(r_v4, "XXXX", "- UB>V meta-left");  -- :1141 len=5 conv XXXXX,00000 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_1111 - 'W'; chk(r_v4, "XXXX", "- UB>V meta-right");  -- :1141 len=5 conv 01111,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := '1' - cU_0011; chk(std_logic_vector(r_u4), "1110", "- BU aligned0");  -- :1020 len=5 conv 00001,00011 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := '0' - cU_1111; chk(std_logic_vector(r_u4), "0001", "- BU aligned1");  -- :1020 len=5 conv 00000,01111 -> 0001 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := 'H' - cU_101; chk(std_logic_vector(r_u3), "100", "- BU aligned2");  -- :1020 len=4 conv 0001,0101 -> 100 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := '1' - cU_1111; chk(std_logic_vector(r_u4), "0010", "- BU shift0");  -- :1020 len=5 conv 00001,01111 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := '0' - cU_101_a; chk(std_logic_vector(r_u3), "011", "- BU shift1");  -- :1020 len=4 conv 0000,0101 -> 011 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u5 := 'H' - cU_01111; chk(std_logic_vector(r_u5), "10010", "- BU shift2");  -- :1020 len=6 conv 000001,001111 -> 10010 (CONV_UNSIGNED(.,len-1) keeps the low 5)
    r_u4 := 'H' - cU_0011; chk(std_logic_vector(r_u4), "1110", "- BU H/L");  -- :1020 len=5 conv 00001,00011 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := 'U' - cU_1111; chk(std_logic_vector(r_u4), "XXXX", "- BU meta-left");  -- :1020 len=5 conv XXXXX,01111 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := '0' - cU_01X0; chk(std_logic_vector(r_u4), "XXXX", "- BU meta-right");  -- :1020 len=5 conv 00000,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := '1' - cU_0011; chk(r_v4, "1110", "- BU>V aligned0");  -- :1152 len=5 conv 00001,00011 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := '0' - cU_1111; chk(r_v4, "0001", "- BU>V aligned1");  -- :1152 len=5 conv 00000,01111 -> 0001 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := 'H' - cU_101; chk(r_v3, "100", "- BU>V aligned2");  -- :1152 len=4 conv 0001,0101 -> 100 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := '1' - cU_1111; chk(r_v4, "0010", "- BU>V shift0");  -- :1152 len=5 conv 00001,01111 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := '0' - cU_101_a; chk(r_v3, "011", "- BU>V shift1");  -- :1152 len=4 conv 0000,0101 -> 011 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v5 := 'H' - cU_01111; chk(r_v5, "10010", "- BU>V shift2");  -- :1152 len=6 conv 000001,001111 -> 10010 (CONV_UNSIGNED(.,len-1) keeps the low 5)
    r_v4 := 'H' - cU_0011; chk(r_v4, "1110", "- BU>V H/L");  -- :1152 len=5 conv 00001,00011 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := 'U' - cU_1111; chk(r_v4, "XXXX", "- BU>V meta-left");  -- :1152 len=5 conv XXXXX,01111 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := '0' - cU_01X0; chk(r_v4, "XXXX", "- BU>V meta-right");  -- :1152 len=5 conv 00000,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_s4 := cS_0011_a - '1'; chk(std_logic_vector(r_s4), "0010", "- SB aligned0");  -- :1031 len=4 conv 0011,0001 -> 0010
    r_s4 := cS_1111 - '0'; chk(std_logic_vector(r_s4), "1111", "- SB aligned1");  -- :1031 len=4 conv 1111,0000 -> 1111
    r_s3 := cS_110 - 'H'; chk(std_logic_vector(r_s3), "101", "- SB aligned2");  -- :1031 len=3 conv 110,001 -> 101
    r_s4 := cS_0011 - '0'; chk(std_logic_vector(r_s4), "0011", "- SB shift0");  -- :1031 len=4 conv 0011,0000 -> 0011
    r_s4 := cS_1111 - 'H'; chk(std_logic_vector(r_s4), "1110", "- SB shift1");  -- :1031 len=4 conv 1111,0001 -> 1110
    r_s3 := cS_110_a - 'L'; chk(std_logic_vector(r_s3), "110", "- SB shift2");  -- :1031 len=3 conv 110,000 -> 110
    r_s4 := cS_H0L1 - '1'; chk(std_logic_vector(r_s4), "1000", "- SB H/L");  -- :1031 len=4 conv 1001,0001 -> 1000
    r_s4 := cS_0Z10 - '0'; chk(std_logic_vector(r_s4), "XXXX", "- SB meta-left");  -- :1031 len=4 conv XXXX,0000 -> XXXX
    r_s4 := cS_1111 - 'X'; chk(std_logic_vector(r_s4), "XXXX", "- SB meta-right");  -- :1031 len=4 conv 1111,XXXX -> XXXX
    r_v4 := cS_0011_a - '1'; chk(r_v4, "0010", "- SB>V aligned0");  -- :1163 len=4 conv 0011,0001 -> 0010
    r_v4 := cS_1111 - '0'; chk(r_v4, "1111", "- SB>V aligned1");  -- :1163 len=4 conv 1111,0000 -> 1111
    r_v3 := cS_110 - 'H'; chk(r_v3, "101", "- SB>V aligned2");  -- :1163 len=3 conv 110,001 -> 101
    r_v4 := cS_0011 - '0'; chk(r_v4, "0011", "- SB>V shift0");  -- :1163 len=4 conv 0011,0000 -> 0011
    r_v4 := cS_1111 - 'H'; chk(r_v4, "1110", "- SB>V shift1");  -- :1163 len=4 conv 1111,0001 -> 1110
    r_v3 := cS_110_a - 'L'; chk(r_v3, "110", "- SB>V shift2");  -- :1163 len=3 conv 110,000 -> 110
    r_v4 := cS_H0L1 - '1'; chk(r_v4, "1000", "- SB>V H/L");  -- :1163 len=4 conv 1001,0001 -> 1000
    r_v4 := cS_0Z10 - '0'; chk(r_v4, "XXXX", "- SB>V meta-left");  -- :1163 len=4 conv XXXX,0000 -> XXXX
    r_v4 := cS_1111 - 'X'; chk(r_v4, "XXXX", "- SB>V meta-right");  -- :1163 len=4 conv 1111,XXXX -> XXXX
    r_s4 := '1' - cS_0011; chk(std_logic_vector(r_s4), "1110", "- BS aligned0");  -- :1041 len=4 conv 0001,0011 -> 1110
    r_s4 := '0' - cS_1111; chk(std_logic_vector(r_s4), "0001", "- BS aligned1");  -- :1041 len=4 conv 0000,1111 -> 0001
    r_s3 := 'H' - cS_110; chk(std_logic_vector(r_s3), "011", "- BS aligned2");  -- :1041 len=3 conv 001,110 -> 011
    r_s4 := '1' - cS_1111; chk(std_logic_vector(r_s4), "0010", "- BS shift0");  -- :1041 len=4 conv 0001,1111 -> 0010
    r_s3 := '0' - cS_110_a; chk(std_logic_vector(r_s3), "010", "- BS shift1");  -- :1041 len=3 conv 000,110 -> 010
    r_s5 := 'H' - cS_00011; chk(std_logic_vector(r_s5), "11110", "- BS shift2");  -- :1041 len=5 conv 00001,00011 -> 11110
    r_s4 := 'H' - cS_0011; chk(std_logic_vector(r_s4), "1110", "- BS H/L");  -- :1041 len=4 conv 0001,0011 -> 1110
    r_s4 := '-' - cS_1111; chk(std_logic_vector(r_s4), "XXXX", "- BS meta-left");  -- :1041 len=4 conv XXXX,1111 -> XXXX
    r_s4 := '0' - cS_0Z10; chk(std_logic_vector(r_s4), "XXXX", "- BS meta-right");  -- :1041 len=4 conv 0000,XXXX -> XXXX
    r_v4 := '1' - cS_0011; chk(r_v4, "1110", "- BS>V aligned0");  -- :1174 len=4 conv 0001,0011 -> 1110
    r_v4 := '0' - cS_1111; chk(r_v4, "0001", "- BS>V aligned1");  -- :1174 len=4 conv 0000,1111 -> 0001
    r_v3 := 'H' - cS_110; chk(r_v3, "011", "- BS>V aligned2");  -- :1174 len=3 conv 001,110 -> 011
    r_v4 := '1' - cS_1111; chk(r_v4, "0010", "- BS>V shift0");  -- :1174 len=4 conv 0001,1111 -> 0010
    r_v3 := '0' - cS_110_a; chk(r_v3, "010", "- BS>V shift1");  -- :1174 len=3 conv 000,110 -> 010
    r_v5 := 'H' - cS_00011; chk(r_v5, "11110", "- BS>V shift2");  -- :1174 len=5 conv 00001,00011 -> 11110
    r_v4 := 'H' - cS_0011; chk(r_v4, "1110", "- BS>V H/L");  -- :1174 len=4 conv 0001,0011 -> 1110
    r_v4 := '-' - cS_1111; chk(r_v4, "XXXX", "- BS>V meta-left");  -- :1174 len=4 conv XXXX,1111 -> XXXX
    r_v4 := '0' - cS_0Z10; chk(r_v4, "XXXX", "- BS>V meta-right");  -- :1174 len=4 conv 0000,XXXX -> XXXX
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
