-- fsim: top=e2_audit_synopsys_arith_1(t) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys STD_LOGIC_ARITH "+" (third_party/synopsys-ieee/std_logic_arith.vhdl, the body is the definition):
-- every overload (UNSIGNED/SIGNED/INTEGER/STD_ULOGIC operands, UNSIGNED/SIGNED/STD_LOGIC_VECTOR result), ordinary values, wrap, H/L, metavalues.
-- Expected values: operands convert with CONV_UNSIGNED/CONV_SIGNED (:2093-2260) to the length of the overload, then plus/unsigned_plus (:518-597).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_1 is end entity;

architecture t of e2_audit_synopsys_arith_1 is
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
    r_u4 := cU_0011_a + cU_0011; chk(std_logic_vector(r_u4), "0110", "+ UU aligned0");  -- :671 len=4 conv 0011,0011 -> 0110
    r_u4 := cU_1111 + cU_1111; chk(std_logic_vector(r_u4), "1110", "+ UU aligned1");  -- :671 len=4 conv 1111,1111 -> 1110
    r_u3 := cU_101 + cU_101; chk(std_logic_vector(r_u3), "010", "+ UU aligned2");  -- :671 len=3 conv 101,101 -> 010
    r_u4 := cU_0011 + cU_1111; chk(std_logic_vector(r_u4), "0010", "+ UU shift0");  -- :671 len=4 conv 0011,1111 -> 0010
    r_u4 := cU_1111 + cU_101_a; chk(std_logic_vector(r_u4), "0100", "+ UU shift1");  -- :671 len=4 conv 1111,0101 -> 0100
    r_u5 := cU_101_a + cU_01111; chk(std_logic_vector(r_u5), "10100", "+ UU shift2");  -- :671 len=5 conv 00101,01111 -> 10100
    r_u4 := cU_H0L1 + cU_0011; chk(std_logic_vector(r_u4), "1100", "+ UU H/L");  -- :671 len=4 conv 1001,0011 -> 1100
    r_u4 := cU_01X0 + cU_1111; chk(std_logic_vector(r_u4), "XXXX", "+ UU meta-left");  -- :671 len=4 conv XXXX,1111 -> XXXX
    r_u4 := cU_1111 + cU_01X0; chk(std_logic_vector(r_u4), "XXXX", "+ UU meta-right");  -- :671 len=4 conv 1111,XXXX -> XXXX
    r_v4 := cU_0011_a + cU_0011; chk(r_v4, "0110", "+ UU>V aligned0");  -- :794 len=4 conv 0011,0011 -> 0110
    r_v4 := cU_1111 + cU_1111; chk(r_v4, "1110", "+ UU>V aligned1");  -- :794 len=4 conv 1111,1111 -> 1110
    r_v3 := cU_101 + cU_101; chk(r_v3, "010", "+ UU>V aligned2");  -- :794 len=3 conv 101,101 -> 010
    r_v4 := cU_0011 + cU_1111; chk(r_v4, "0010", "+ UU>V shift0");  -- :794 len=4 conv 0011,1111 -> 0010
    r_v4 := cU_1111 + cU_101_a; chk(r_v4, "0100", "+ UU>V shift1");  -- :794 len=4 conv 1111,0101 -> 0100
    r_v5 := cU_101_a + cU_01111; chk(r_v5, "10100", "+ UU>V shift2");  -- :794 len=5 conv 00101,01111 -> 10100
    r_v4 := cU_H0L1 + cU_0011; chk(r_v4, "1100", "+ UU>V H/L");  -- :794 len=4 conv 1001,0011 -> 1100
    r_v4 := cU_01X0 + cU_1111; chk(r_v4, "XXXX", "+ UU>V meta-left");  -- :794 len=4 conv XXXX,1111 -> XXXX
    r_v4 := cU_1111 + cU_01X0; chk(r_v4, "XXXX", "+ UU>V meta-right");  -- :794 len=4 conv 1111,XXXX -> XXXX
    r_s4 := cS_0011_a + cS_0011; chk(std_logic_vector(r_s4), "0110", "+ SS aligned0");  -- :681 len=4 conv 0011,0011 -> 0110
    r_s4 := cS_1111 + cS_1111; chk(std_logic_vector(r_s4), "1110", "+ SS aligned1");  -- :681 len=4 conv 1111,1111 -> 1110
    r_s3 := cS_110 + cS_110; chk(std_logic_vector(r_s3), "100", "+ SS aligned2");  -- :681 len=3 conv 110,110 -> 100
    r_s4 := cS_0011 + cS_1111; chk(std_logic_vector(r_s4), "0010", "+ SS shift0");  -- :681 len=4 conv 0011,1111 -> 0010
    r_s4 := cS_1111 + cS_110_a; chk(std_logic_vector(r_s4), "1101", "+ SS shift1");  -- :681 len=4 conv 1111,1110 -> 1101
    r_s5 := cS_110_a + cS_00011; chk(std_logic_vector(r_s5), "00001", "+ SS shift2");  -- :681 len=5 conv 11110,00011 -> 00001
    r_s4 := cS_H0L1 + cS_0011; chk(std_logic_vector(r_s4), "1100", "+ SS H/L");  -- :681 len=4 conv 1001,0011 -> 1100
    r_s4 := cS_0Z10 + cS_1111; chk(std_logic_vector(r_s4), "XXXX", "+ SS meta-left");  -- :681 len=4 conv XXXX,1111 -> XXXX
    r_s4 := cS_1111 + cS_0Z10; chk(std_logic_vector(r_s4), "XXXX", "+ SS meta-right");  -- :681 len=4 conv 1111,XXXX -> XXXX
    r_v4 := cS_0011_a + cS_0011; chk(r_v4, "0110", "+ SS>V aligned0");  -- :805 len=4 conv 0011,0011 -> 0110
    r_v4 := cS_1111 + cS_1111; chk(r_v4, "1110", "+ SS>V aligned1");  -- :805 len=4 conv 1111,1111 -> 1110
    r_v3 := cS_110 + cS_110; chk(r_v3, "100", "+ SS>V aligned2");  -- :805 len=3 conv 110,110 -> 100
    r_v4 := cS_0011 + cS_1111; chk(r_v4, "0010", "+ SS>V shift0");  -- :805 len=4 conv 0011,1111 -> 0010
    r_v4 := cS_1111 + cS_110_a; chk(r_v4, "1101", "+ SS>V shift1");  -- :805 len=4 conv 1111,1110 -> 1101
    r_v5 := cS_110_a + cS_00011; chk(r_v5, "00001", "+ SS>V shift2");  -- :805 len=5 conv 11110,00011 -> 00001
    r_v4 := cS_H0L1 + cS_0011; chk(r_v4, "1100", "+ SS>V H/L");  -- :805 len=4 conv 1001,0011 -> 1100
    r_v4 := cS_0Z10 + cS_1111; chk(r_v4, "XXXX", "+ SS>V meta-left");  -- :805 len=4 conv XXXX,1111 -> XXXX
    r_v4 := cS_1111 + cS_0Z10; chk(r_v4, "XXXX", "+ SS>V meta-right");  -- :805 len=4 conv 1111,XXXX -> XXXX
    r_u4 := cU_0011_a + 3; chk(std_logic_vector(r_u4), "0110", "+ UI aligned0");  -- :711 len=5 conv 00011,00011 -> 0110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_1111 + (-1); chk(std_logic_vector(r_u4), "1110", "+ UI aligned1");  -- :711 len=5 conv 01111,11111 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := cU_101 + 5; chk(std_logic_vector(r_u3), "010", "+ UI aligned2");  -- :711 len=4 conv 0101,0101 -> 010 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := cU_0011 + (-1); chk(std_logic_vector(r_u4), "0010", "+ UI shift0");  -- :711 len=5 conv 00011,11111 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_1111 + 5; chk(std_logic_vector(r_u4), "0100", "+ UI shift1");  -- :711 len=5 conv 01111,00101 -> 0100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := cU_101_a + 6; chk(std_logic_vector(r_u3), "011", "+ UI shift2");  -- :711 len=4 conv 0101,0110 -> 011 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := cU_H0L1 + 3; chk(std_logic_vector(r_u4), "1100", "+ UI H/L");  -- :711 len=5 conv 01001,00011 -> 1100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_01X0 + (-1); chk(std_logic_vector(r_u4), "XXXX", "+ UI meta-left");  -- :711 len=5 conv XXXXX,11111 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_0011_a + 3; chk(r_v4, "0110", "+ UI>V aligned0");  -- :838 len=5 conv 00011,00011 -> 0110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_1111 + (-1); chk(r_v4, "1110", "+ UI>V aligned1");  -- :838 len=5 conv 01111,11111 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := cU_101 + 5; chk(r_v3, "010", "+ UI>V aligned2");  -- :838 len=4 conv 0101,0101 -> 010 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := cU_0011 + (-1); chk(r_v4, "0010", "+ UI>V shift0");  -- :838 len=5 conv 00011,11111 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_1111 + 5; chk(r_v4, "0100", "+ UI>V shift1");  -- :838 len=5 conv 01111,00101 -> 0100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := cU_101_a + 6; chk(r_v3, "011", "+ UI>V shift2");  -- :838 len=4 conv 0101,0110 -> 011 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := cU_H0L1 + 3; chk(r_v4, "1100", "+ UI>V H/L");  -- :838 len=5 conv 01001,00011 -> 1100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_01X0 + (-1); chk(r_v4, "XXXX", "+ UI>V meta-left");  -- :838 len=5 conv XXXXX,11111 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := 3 + cU_0011; chk(std_logic_vector(r_u4), "0110", "+ IU aligned0");  -- :722 len=5 conv 00011,00011 -> 0110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := (-1) + cU_1111; chk(std_logic_vector(r_u4), "1110", "+ IU aligned1");  -- :722 len=5 conv 11111,01111 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := 5 + cU_101; chk(std_logic_vector(r_u3), "010", "+ IU aligned2");  -- :722 len=4 conv 0101,0101 -> 010 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := 3 + cU_1111; chk(std_logic_vector(r_u4), "0010", "+ IU shift0");  -- :722 len=5 conv 00011,01111 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := (-1) + cU_101_a; chk(std_logic_vector(r_u3), "100", "+ IU shift1");  -- :722 len=4 conv 1111,0101 -> 100 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u5 := 5 + cU_01111; chk(std_logic_vector(r_u5), "10100", "+ IU shift2");  -- :722 len=6 conv 000101,001111 -> 10100 (CONV_UNSIGNED(.,len-1) keeps the low 5)
    r_u4 := 100 + cU_0011; chk(std_logic_vector(r_u4), "0111", "+ IU H/L");  -- :722 len=5 conv 00100,00011 -> 0111 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := (-1) + cU_01X0; chk(std_logic_vector(r_u4), "XXXX", "+ IU meta-right");  -- :722 len=5 conv 11111,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := 3 + cU_0011; chk(r_v4, "0110", "+ IU>V aligned0");  -- :849 len=5 conv 00011,00011 -> 0110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := (-1) + cU_1111; chk(r_v4, "1110", "+ IU>V aligned1");  -- :849 len=5 conv 11111,01111 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := 5 + cU_101; chk(r_v3, "010", "+ IU>V aligned2");  -- :849 len=4 conv 0101,0101 -> 010 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := 3 + cU_1111; chk(r_v4, "0010", "+ IU>V shift0");  -- :849 len=5 conv 00011,01111 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := (-1) + cU_101_a; chk(r_v3, "100", "+ IU>V shift1");  -- :849 len=4 conv 1111,0101 -> 100 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v5 := 5 + cU_01111; chk(r_v5, "10100", "+ IU>V shift2");  -- :849 len=6 conv 000101,001111 -> 10100 (CONV_UNSIGNED(.,len-1) keeps the low 5)
    r_v4 := 100 + cU_0011; chk(r_v4, "0111", "+ IU>V H/L");  -- :849 len=5 conv 00100,00011 -> 0111 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := (-1) + cU_01X0; chk(r_v4, "XXXX", "+ IU>V meta-right");  -- :849 len=5 conv 11111,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_s4 := cS_0011_a + 3; chk(std_logic_vector(r_s4), "0110", "+ SI aligned0");  -- :733 len=4 conv 0011,0011 -> 0110
    r_s4 := cS_1111 + (-1); chk(std_logic_vector(r_s4), "1110", "+ SI aligned1");  -- :733 len=4 conv 1111,1111 -> 1110
    r_s3 := cS_110 + 5; chk(std_logic_vector(r_s3), "011", "+ SI aligned2");  -- :733 len=3 conv 110,101 -> 011
    r_s4 := cS_0011 + (-1); chk(std_logic_vector(r_s4), "0010", "+ SI shift0");  -- :733 len=4 conv 0011,1111 -> 0010
    r_s4 := cS_1111 + 5; chk(std_logic_vector(r_s4), "0100", "+ SI shift1");  -- :733 len=4 conv 1111,0101 -> 0100
    r_s3 := cS_110_a + 6; chk(std_logic_vector(r_s3), "100", "+ SI shift2");  -- :733 len=3 conv 110,110 -> 100
    r_s4 := cS_H0L1 + 3; chk(std_logic_vector(r_s4), "1100", "+ SI H/L");  -- :733 len=4 conv 1001,0011 -> 1100
    r_s4 := cS_0Z10 + (-1); chk(std_logic_vector(r_s4), "XXXX", "+ SI meta-left");  -- :733 len=4 conv XXXX,1111 -> XXXX
    r_v4 := cS_0011_a + 3; chk(r_v4, "0110", "+ SI>V aligned0");  -- :860 len=4 conv 0011,0011 -> 0110
    r_v4 := cS_1111 + (-1); chk(r_v4, "1110", "+ SI>V aligned1");  -- :860 len=4 conv 1111,1111 -> 1110
    r_v3 := cS_110 + 5; chk(r_v3, "011", "+ SI>V aligned2");  -- :860 len=3 conv 110,101 -> 011
    r_v4 := cS_0011 + (-1); chk(r_v4, "0010", "+ SI>V shift0");  -- :860 len=4 conv 0011,1111 -> 0010
    r_v4 := cS_1111 + 5; chk(r_v4, "0100", "+ SI>V shift1");  -- :860 len=4 conv 1111,0101 -> 0100
    r_v3 := cS_110_a + 6; chk(r_v3, "100", "+ SI>V shift2");  -- :860 len=3 conv 110,110 -> 100
    r_v4 := cS_H0L1 + 3; chk(r_v4, "1100", "+ SI>V H/L");  -- :860 len=4 conv 1001,0011 -> 1100
    r_v4 := cS_0Z10 + (-1); chk(r_v4, "XXXX", "+ SI>V meta-left");  -- :860 len=4 conv XXXX,1111 -> XXXX
    r_s4 := 3 + cS_0011; chk(std_logic_vector(r_s4), "0110", "+ IS aligned0");  -- :743 len=4 conv 0011,0011 -> 0110
    r_s4 := (-1) + cS_1111; chk(std_logic_vector(r_s4), "1110", "+ IS aligned1");  -- :743 len=4 conv 1111,1111 -> 1110
    r_s3 := 5 + cS_110; chk(std_logic_vector(r_s3), "011", "+ IS aligned2");  -- :743 len=3 conv 101,110 -> 011
    r_s4 := 3 + cS_1111; chk(std_logic_vector(r_s4), "0010", "+ IS shift0");  -- :743 len=4 conv 0011,1111 -> 0010
    r_s3 := (-1) + cS_110_a; chk(std_logic_vector(r_s3), "101", "+ IS shift1");  -- :743 len=3 conv 111,110 -> 101
    r_s5 := 5 + cS_00011; chk(std_logic_vector(r_s5), "01000", "+ IS shift2");  -- :743 len=5 conv 00101,00011 -> 01000
    r_s4 := 100 + cS_0011; chk(std_logic_vector(r_s4), "0111", "+ IS H/L");  -- :743 len=4 conv 0100,0011 -> 0111
    r_s4 := (-1) + cS_0Z10; chk(std_logic_vector(r_s4), "XXXX", "+ IS meta-right");  -- :743 len=4 conv 1111,XXXX -> XXXX
    r_v4 := 3 + cS_0011; chk(r_v4, "0110", "+ IS>V aligned0");  -- :871 len=4 conv 0011,0011 -> 0110
    r_v4 := (-1) + cS_1111; chk(r_v4, "1110", "+ IS>V aligned1");  -- :871 len=4 conv 1111,1111 -> 1110
    r_v3 := 5 + cS_110; chk(r_v3, "011", "+ IS>V aligned2");  -- :871 len=3 conv 101,110 -> 011
    r_v4 := 3 + cS_1111; chk(r_v4, "0010", "+ IS>V shift0");  -- :871 len=4 conv 0011,1111 -> 0010
    r_v3 := (-1) + cS_110_a; chk(r_v3, "101", "+ IS>V shift1");  -- :871 len=3 conv 111,110 -> 101
    r_v5 := 5 + cS_00011; chk(r_v5, "01000", "+ IS>V shift2");  -- :871 len=5 conv 00101,00011 -> 01000
    r_v4 := 100 + cS_0011; chk(r_v4, "0111", "+ IS>V H/L");  -- :871 len=4 conv 0100,0011 -> 0111
    r_v4 := (-1) + cS_0Z10; chk(r_v4, "XXXX", "+ IS>V meta-right");  -- :871 len=4 conv 1111,XXXX -> XXXX
    r_u4 := cU_0011_a + '1'; chk(std_logic_vector(r_u4), "0100", "+ UB aligned0");  -- :753 len=4 conv 0011,0001 -> 0100
    r_u4 := cU_1111 + '0'; chk(std_logic_vector(r_u4), "1111", "+ UB aligned1");  -- :753 len=4 conv 1111,0000 -> 1111
    r_u3 := cU_101 + 'H'; chk(std_logic_vector(r_u3), "110", "+ UB aligned2");  -- :753 len=3 conv 101,001 -> 110
    r_u4 := cU_0011 + '0'; chk(std_logic_vector(r_u4), "0011", "+ UB shift0");  -- :753 len=4 conv 0011,0000 -> 0011
    r_u4 := cU_1111 + 'H'; chk(std_logic_vector(r_u4), "0000", "+ UB shift1");  -- :753 len=4 conv 1111,0001 -> 0000
    r_u3 := cU_101_a + 'L'; chk(std_logic_vector(r_u3), "101", "+ UB shift2");  -- :753 len=3 conv 101,000 -> 101
    r_u4 := cU_H0L1 + '1'; chk(std_logic_vector(r_u4), "1010", "+ UB H/L");  -- :753 len=4 conv 1001,0001 -> 1010
    r_u4 := cU_01X0 + '0'; chk(std_logic_vector(r_u4), "XXXX", "+ UB meta-left");  -- :753 len=4 conv XXXX,0000 -> XXXX
    r_u4 := cU_1111 + 'W'; chk(std_logic_vector(r_u4), "XXXX", "+ UB meta-right");  -- :753 len=4 conv 1111,XXXX -> XXXX
    r_v4 := cU_0011_a + '1'; chk(r_v4, "0100", "+ UB>V aligned0");  -- :882 len=4 conv 0011,0001 -> 0100
    r_v4 := cU_1111 + '0'; chk(r_v4, "1111", "+ UB>V aligned1");  -- :882 len=4 conv 1111,0000 -> 1111
    r_v3 := cU_101 + 'H'; chk(r_v3, "110", "+ UB>V aligned2");  -- :882 len=3 conv 101,001 -> 110
    r_v4 := cU_0011 + '0'; chk(r_v4, "0011", "+ UB>V shift0");  -- :882 len=4 conv 0011,0000 -> 0011
    r_v4 := cU_1111 + 'H'; chk(r_v4, "0000", "+ UB>V shift1");  -- :882 len=4 conv 1111,0001 -> 0000
    r_v3 := cU_101_a + 'L'; chk(r_v3, "101", "+ UB>V shift2");  -- :882 len=3 conv 101,000 -> 101
    r_v4 := cU_H0L1 + '1'; chk(r_v4, "1010", "+ UB>V H/L");  -- :882 len=4 conv 1001,0001 -> 1010
    r_v4 := cU_01X0 + '0'; chk(r_v4, "XXXX", "+ UB>V meta-left");  -- :882 len=4 conv XXXX,0000 -> XXXX
    r_v4 := cU_1111 + 'W'; chk(r_v4, "XXXX", "+ UB>V meta-right");  -- :882 len=4 conv 1111,XXXX -> XXXX
    r_u4 := '1' + cU_0011; chk(std_logic_vector(r_u4), "0100", "+ BU aligned0");  -- :763 len=4 conv 0001,0011 -> 0100
    r_u4 := '0' + cU_1111; chk(std_logic_vector(r_u4), "1111", "+ BU aligned1");  -- :763 len=4 conv 0000,1111 -> 1111
    r_u3 := 'H' + cU_101; chk(std_logic_vector(r_u3), "110", "+ BU aligned2");  -- :763 len=3 conv 001,101 -> 110
    r_u4 := '1' + cU_1111; chk(std_logic_vector(r_u4), "0000", "+ BU shift0");  -- :763 len=4 conv 0001,1111 -> 0000
    r_u3 := '0' + cU_101_a; chk(std_logic_vector(r_u3), "101", "+ BU shift1");  -- :763 len=3 conv 000,101 -> 101
    r_u5 := 'H' + cU_01111; chk(std_logic_vector(r_u5), "10000", "+ BU shift2");  -- :763 len=5 conv 00001,01111 -> 10000
    r_u4 := 'H' + cU_0011; chk(std_logic_vector(r_u4), "0100", "+ BU H/L");  -- :763 len=4 conv 0001,0011 -> 0100
    r_u4 := 'U' + cU_1111; chk(std_logic_vector(r_u4), "XXXX", "+ BU meta-left");  -- :763 len=4 conv XXXX,1111 -> XXXX
    r_u4 := '0' + cU_01X0; chk(std_logic_vector(r_u4), "XXXX", "+ BU meta-right");  -- :763 len=4 conv 0000,XXXX -> XXXX
    r_v4 := '1' + cU_0011; chk(r_v4, "0100", "+ BU>V aligned0");  -- :893 len=4 conv 0001,0011 -> 0100
    r_v4 := '0' + cU_1111; chk(r_v4, "1111", "+ BU>V aligned1");  -- :893 len=4 conv 0000,1111 -> 1111
    r_v3 := 'H' + cU_101; chk(r_v3, "110", "+ BU>V aligned2");  -- :893 len=3 conv 001,101 -> 110
    r_v4 := '1' + cU_1111; chk(r_v4, "0000", "+ BU>V shift0");  -- :893 len=4 conv 0001,1111 -> 0000
    r_v3 := '0' + cU_101_a; chk(r_v3, "101", "+ BU>V shift1");  -- :893 len=3 conv 000,101 -> 101
    r_v5 := 'H' + cU_01111; chk(r_v5, "10000", "+ BU>V shift2");  -- :893 len=5 conv 00001,01111 -> 10000
    r_v4 := 'H' + cU_0011; chk(r_v4, "0100", "+ BU>V H/L");  -- :893 len=4 conv 0001,0011 -> 0100
    r_v4 := 'U' + cU_1111; chk(r_v4, "XXXX", "+ BU>V meta-left");  -- :893 len=4 conv XXXX,1111 -> XXXX
    r_v4 := '0' + cU_01X0; chk(r_v4, "XXXX", "+ BU>V meta-right");  -- :893 len=4 conv 0000,XXXX -> XXXX
    r_s4 := cS_0011_a + '1'; chk(std_logic_vector(r_s4), "0100", "+ SB aligned0");  -- :773 len=4 conv 0011,0001 -> 0100
    r_s4 := cS_1111 + '0'; chk(std_logic_vector(r_s4), "1111", "+ SB aligned1");  -- :773 len=4 conv 1111,0000 -> 1111
    r_s3 := cS_110 + 'H'; chk(std_logic_vector(r_s3), "111", "+ SB aligned2");  -- :773 len=3 conv 110,001 -> 111
    r_s4 := cS_0011 + '0'; chk(std_logic_vector(r_s4), "0011", "+ SB shift0");  -- :773 len=4 conv 0011,0000 -> 0011
    r_s4 := cS_1111 + 'H'; chk(std_logic_vector(r_s4), "0000", "+ SB shift1");  -- :773 len=4 conv 1111,0001 -> 0000
    r_s3 := cS_110_a + 'L'; chk(std_logic_vector(r_s3), "110", "+ SB shift2");  -- :773 len=3 conv 110,000 -> 110
    r_s4 := cS_H0L1 + '1'; chk(std_logic_vector(r_s4), "1010", "+ SB H/L");  -- :773 len=4 conv 1001,0001 -> 1010
    r_s4 := cS_0Z10 + '0'; chk(std_logic_vector(r_s4), "XXXX", "+ SB meta-left");  -- :773 len=4 conv XXXX,0000 -> XXXX
    r_s4 := cS_1111 + 'X'; chk(std_logic_vector(r_s4), "XXXX", "+ SB meta-right");  -- :773 len=4 conv 1111,XXXX -> XXXX
    r_v4 := cS_0011_a + '1'; chk(r_v4, "0100", "+ SB>V aligned0");  -- :904 len=4 conv 0011,0001 -> 0100
    r_v4 := cS_1111 + '0'; chk(r_v4, "1111", "+ SB>V aligned1");  -- :904 len=4 conv 1111,0000 -> 1111
    r_v3 := cS_110 + 'H'; chk(r_v3, "111", "+ SB>V aligned2");  -- :904 len=3 conv 110,001 -> 111
    r_v4 := cS_0011 + '0'; chk(r_v4, "0011", "+ SB>V shift0");  -- :904 len=4 conv 0011,0000 -> 0011
    r_v4 := cS_1111 + 'H'; chk(r_v4, "0000", "+ SB>V shift1");  -- :904 len=4 conv 1111,0001 -> 0000
    r_v3 := cS_110_a + 'L'; chk(r_v3, "110", "+ SB>V shift2");  -- :904 len=3 conv 110,000 -> 110
    r_v4 := cS_H0L1 + '1'; chk(r_v4, "1010", "+ SB>V H/L");  -- :904 len=4 conv 1001,0001 -> 1010
    r_v4 := cS_0Z10 + '0'; chk(r_v4, "XXXX", "+ SB>V meta-left");  -- :904 len=4 conv XXXX,0000 -> XXXX
    r_v4 := cS_1111 + 'X'; chk(r_v4, "XXXX", "+ SB>V meta-right");  -- :904 len=4 conv 1111,XXXX -> XXXX
    r_s4 := '1' + cS_0011; chk(std_logic_vector(r_s4), "0100", "+ BS aligned0");  -- :783 len=4 conv 0001,0011 -> 0100
    r_s4 := '0' + cS_1111; chk(std_logic_vector(r_s4), "1111", "+ BS aligned1");  -- :783 len=4 conv 0000,1111 -> 1111
    r_s3 := 'H' + cS_110; chk(std_logic_vector(r_s3), "111", "+ BS aligned2");  -- :783 len=3 conv 001,110 -> 111
    r_s4 := '1' + cS_1111; chk(std_logic_vector(r_s4), "0000", "+ BS shift0");  -- :783 len=4 conv 0001,1111 -> 0000
    r_s3 := '0' + cS_110_a; chk(std_logic_vector(r_s3), "110", "+ BS shift1");  -- :783 len=3 conv 000,110 -> 110
    r_s5 := 'H' + cS_00011; chk(std_logic_vector(r_s5), "00100", "+ BS shift2");  -- :783 len=5 conv 00001,00011 -> 00100
    r_s4 := 'H' + cS_0011; chk(std_logic_vector(r_s4), "0100", "+ BS H/L");  -- :783 len=4 conv 0001,0011 -> 0100
    r_s4 := '-' + cS_1111; chk(std_logic_vector(r_s4), "XXXX", "+ BS meta-left");  -- :783 len=4 conv XXXX,1111 -> XXXX
    r_s4 := '0' + cS_0Z10; chk(std_logic_vector(r_s4), "XXXX", "+ BS meta-right");  -- :783 len=4 conv 0000,XXXX -> XXXX
    r_v4 := '1' + cS_0011; chk(r_v4, "0100", "+ BS>V aligned0");  -- :915 len=4 conv 0001,0011 -> 0100
    r_v4 := '0' + cS_1111; chk(r_v4, "1111", "+ BS>V aligned1");  -- :915 len=4 conv 0000,1111 -> 1111
    r_v3 := 'H' + cS_110; chk(r_v3, "111", "+ BS>V aligned2");  -- :915 len=3 conv 001,110 -> 111
    r_v4 := '1' + cS_1111; chk(r_v4, "0000", "+ BS>V shift0");  -- :915 len=4 conv 0001,1111 -> 0000
    r_v3 := '0' + cS_110_a; chk(r_v3, "110", "+ BS>V shift1");  -- :915 len=3 conv 000,110 -> 110
    r_v5 := 'H' + cS_00011; chk(r_v5, "00100", "+ BS>V shift2");  -- :915 len=5 conv 00001,00011 -> 00100
    r_v4 := 'H' + cS_0011; chk(r_v4, "0100", "+ BS>V H/L");  -- :915 len=4 conv 0001,0011 -> 0100
    r_v4 := '-' + cS_1111; chk(r_v4, "XXXX", "+ BS>V meta-left");  -- :915 len=4 conv XXXX,1111 -> XXXX
    r_v4 := '0' + cS_0Z10; chk(r_v4, "XXXX", "+ BS>V meta-right");  -- :915 len=4 conv 0000,XXXX -> XXXX
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
