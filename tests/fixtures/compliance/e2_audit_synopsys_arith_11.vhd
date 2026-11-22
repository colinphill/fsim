-- fsim: top=e2_audit_synopsys_arith_11(t) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys STD_LOGIC_ARITH SHL and SHR (third_party/synopsys-ieee/std_logic_arith.vhdl :1879-1999): the COUNT is read with MAKE_BINARY (H=1, L=0); a metavalue anywhere in COUNT gives all X (:1886-1892);
-- bits shift by 2**i for every set COUNT bit i, vacated elements are 0 (SHR of SIGNED: the original sign element, taken raw, :1985-1990); the elements of ARG itself are moved unchanged (a metavalue in ARG is not an error).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_11 is end entity;

architecture t of e2_audit_synopsys_arith_11 is
  constant cS_0 : signed(0 downto 0) := "0";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0011_a : signed(0 to 3) := "0011";
  constant cS_01X0Z : signed(4 downto 0) := "01X0Z";
  constant cS_1 : signed(0 downto 0) := "1";
  constant cS_10010110 : signed(7 downto 0) := "10010110";
  constant cS_1X01 : signed(3 downto 0) := "1X01";
  constant cS_H011 : signed(3 downto 0) := "H011";
  constant cS_L100 : signed(3 downto 0) := "L100";
  constant cU_0 : unsigned(0 downto 0) := "0";
  constant cU_000 : unsigned(2 downto 0) := "000";
  constant cU_001 : unsigned(2 downto 0) := "001";
  constant cU_0011 : unsigned(3 downto 0) := "0011";
  constant cU_0011_a : unsigned(0 to 3) := "0011";
  constant cU_00H : unsigned(2 downto 0) := "00H";
  constant cU_010 : unsigned(2 downto 0) := "010";
  constant cU_011 : unsigned(2 downto 0) := "011";
  constant cU_01X0Z : unsigned(4 downto 0) := "01X0Z";
  constant cU_0L1 : unsigned(2 downto 0) := "0L1";
  constant cU_0X1 : unsigned(2 downto 0) := "0X1";
  constant cU_1 : unsigned(0 downto 0) := "1";
  constant cU_10000 : unsigned(4 downto 0) := "10000";
  constant cU_10010110 : unsigned(7 downto 0) := "10010110";
  constant cU_11 : unsigned(1 downto 0) := "11";
  constant cU_111 : unsigned(2 downto 0) := "111";
  constant cU_1X01 : unsigned(3 downto 0) := "1X01";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant cU_U : unsigned(0 downto 0) := "U";
  constant cU_Z00 : unsigned(2 downto 0) := "Z00";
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
    variable r_s1 : signed(0 downto 0);
    variable r_s4 : signed(3 downto 0);
    variable r_s5 : signed(4 downto 0);
    variable r_s8 : signed(7 downto 0);
    variable r_u1 : unsigned(0 downto 0);
    variable r_u2 : unsigned(1 downto 0);
    variable r_u4 : unsigned(3 downto 0);
    variable r_u5 : unsigned(4 downto 0);
    variable r_u8 : unsigned(7 downto 0);
  begin
    r_u8 := shl(cU_10010110, cU_000); chk(std_logic_vector(r_u8), "10010110", "shl U 10010110/000");  -- :1879 control=MAKE_BINARY(COUNT)=000  -> 10010110
    r_u8 := shl(cU_10010110, cU_001); chk(std_logic_vector(r_u8), "00101100", "shl U 10010110/001");  -- :1879 control=MAKE_BINARY(COUNT)=001  -> 00101100
    r_u8 := shl(cU_10010110, cU_010); chk(std_logic_vector(r_u8), "01011000", "shl U 10010110/010");  -- :1879 control=MAKE_BINARY(COUNT)=010  -> 01011000
    r_u4 := shl(cU_0011_a, cU_011); chk(std_logic_vector(r_u4), "1000", "shl U 0011/011");  -- :1879 control=MAKE_BINARY(COUNT)=011  -> 1000
    r_u4 := shl(cU_0011, cU_111); chk(std_logic_vector(r_u4), "0000", "shl U 0011/111");  -- :1879 control=MAKE_BINARY(COUNT)=111  -> 0000
    r_u4 := shl(cU_0011, cU_1); chk(std_logic_vector(r_u4), "0110", "shl U 0011/1");  -- :1879 control=MAKE_BINARY(COUNT)=1  -> 0110
    r_u4 := shl(cU_1X01, cU_00H); chk(std_logic_vector(r_u4), "X010", "shl U 1X01/00H");  -- :1879 control=MAKE_BINARY(COUNT)=001  -> X010
    r_u4 := shl(cU_1X01, cU_0X1); chk(std_logic_vector(r_u4), "XXXX", "shl U 1X01/0X1");  -- :1879 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_u4 := shl(cU_1X01, cU_Z00); chk(std_logic_vector(r_u4), "XXXX", "shl U 1X01/Z00");  -- :1879 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_u4 := shl(cU_H0L1, cU_U); chk(std_logic_vector(r_u4), "XXXX", "shl U H0L1/U");  -- :1879 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> XXXX
    r_u4 := shl(cU_H0L1, cU_0L1); chk(std_logic_vector(r_u4), "0L10", "shl U H0L1/0L1");  -- :1879 control=MAKE_BINARY(COUNT)=001  -> 0L10
    r_u4 := shl(cU_H0L1, cU_10000); chk(std_logic_vector(r_u4), "0000", "shl U H0L1/10000");  -- :1879 control=MAKE_BINARY(COUNT)=10000  -> 0000
    r_u2 := shl(cU_11, cU_000); chk(std_logic_vector(r_u2), "11", "shl U 11/000");  -- :1879 control=MAKE_BINARY(COUNT)=000  -> 11
    r_u2 := shl(cU_11, cU_001); chk(std_logic_vector(r_u2), "10", "shl U 11/001");  -- :1879 control=MAKE_BINARY(COUNT)=001  -> 10
    r_u2 := shl(cU_11, cU_010); chk(std_logic_vector(r_u2), "00", "shl U 11/010");  -- :1879 control=MAKE_BINARY(COUNT)=010  -> 00
    r_u1 := shl(cU_1, cU_011); chk(std_logic_vector(r_u1), "0", "shl U 1/011");  -- :1879 control=MAKE_BINARY(COUNT)=011  -> 0
    r_u1 := shl(cU_1, cU_111); chk(std_logic_vector(r_u1), "0", "shl U 1/111");  -- :1879 control=MAKE_BINARY(COUNT)=111  -> 0
    r_u1 := shl(cU_1, cU_1); chk(std_logic_vector(r_u1), "0", "shl U 1/1");  -- :1879 control=MAKE_BINARY(COUNT)=1  -> 0
    r_u1 := shl(cU_0, cU_00H); chk(std_logic_vector(r_u1), "0", "shl U 0/00H");  -- :1879 control=MAKE_BINARY(COUNT)=001  -> 0
    r_u1 := shl(cU_0, cU_0X1); chk(std_logic_vector(r_u1), "X", "shl U 0/0X1");  -- :1879 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_u1 := shl(cU_0, cU_Z00); chk(std_logic_vector(r_u1), "X", "shl U 0/Z00");  -- :1879 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_u5 := shl(cU_01X0Z, cU_U); chk(std_logic_vector(r_u5), "XXXXX", "shl U 01X0Z/U");  -- :1879 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> XXXXX
    r_u5 := shl(cU_01X0Z, cU_0L1); chk(std_logic_vector(r_u5), "1X0Z0", "shl U 01X0Z/0L1");  -- :1879 control=MAKE_BINARY(COUNT)=001  -> 1X0Z0
    r_u5 := shl(cU_01X0Z, cU_10000); chk(std_logic_vector(r_u5), "00000", "shl U 01X0Z/10000");  -- :1879 control=MAKE_BINARY(COUNT)=10000  -> 00000
    r_u8 := shr(cU_10010110, cU_000); chk(std_logic_vector(r_u8), "10010110", "shr U 10010110/000");  -- :1938 control=MAKE_BINARY(COUNT)=000  -> 10010110
    r_u8 := shr(cU_10010110, cU_001); chk(std_logic_vector(r_u8), "01001011", "shr U 10010110/001");  -- :1938 control=MAKE_BINARY(COUNT)=001  -> 01001011
    r_u8 := shr(cU_10010110, cU_010); chk(std_logic_vector(r_u8), "00100101", "shr U 10010110/010");  -- :1938 control=MAKE_BINARY(COUNT)=010  -> 00100101
    r_u4 := shr(cU_0011_a, cU_011); chk(std_logic_vector(r_u4), "0000", "shr U 0011/011");  -- :1938 control=MAKE_BINARY(COUNT)=011  -> 0000
    r_u4 := shr(cU_0011, cU_111); chk(std_logic_vector(r_u4), "0000", "shr U 0011/111");  -- :1938 control=MAKE_BINARY(COUNT)=111  -> 0000
    r_u4 := shr(cU_0011, cU_1); chk(std_logic_vector(r_u4), "0001", "shr U 0011/1");  -- :1938 control=MAKE_BINARY(COUNT)=1  -> 0001
    r_u4 := shr(cU_1X01, cU_00H); chk(std_logic_vector(r_u4), "01X0", "shr U 1X01/00H");  -- :1938 control=MAKE_BINARY(COUNT)=001  -> 01X0
    r_u4 := shr(cU_1X01, cU_0X1); chk(std_logic_vector(r_u4), "XXXX", "shr U 1X01/0X1");  -- :1938 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_u4 := shr(cU_1X01, cU_Z00); chk(std_logic_vector(r_u4), "XXXX", "shr U 1X01/Z00");  -- :1938 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_u4 := shr(cU_H0L1, cU_U); chk(std_logic_vector(r_u4), "XXXX", "shr U H0L1/U");  -- :1938 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> XXXX
    r_u4 := shr(cU_H0L1, cU_0L1); chk(std_logic_vector(r_u4), "0H0L", "shr U H0L1/0L1");  -- :1938 control=MAKE_BINARY(COUNT)=001  -> 0H0L
    r_u4 := shr(cU_H0L1, cU_10000); chk(std_logic_vector(r_u4), "0000", "shr U H0L1/10000");  -- :1938 control=MAKE_BINARY(COUNT)=10000  -> 0000
    r_u2 := shr(cU_11, cU_000); chk(std_logic_vector(r_u2), "11", "shr U 11/000");  -- :1938 control=MAKE_BINARY(COUNT)=000  -> 11
    r_u2 := shr(cU_11, cU_001); chk(std_logic_vector(r_u2), "01", "shr U 11/001");  -- :1938 control=MAKE_BINARY(COUNT)=001  -> 01
    r_u2 := shr(cU_11, cU_010); chk(std_logic_vector(r_u2), "00", "shr U 11/010");  -- :1938 control=MAKE_BINARY(COUNT)=010  -> 00
    r_u1 := shr(cU_1, cU_011); chk(std_logic_vector(r_u1), "0", "shr U 1/011");  -- :1938 control=MAKE_BINARY(COUNT)=011  -> 0
    r_u1 := shr(cU_1, cU_111); chk(std_logic_vector(r_u1), "0", "shr U 1/111");  -- :1938 control=MAKE_BINARY(COUNT)=111  -> 0
    r_u1 := shr(cU_1, cU_1); chk(std_logic_vector(r_u1), "0", "shr U 1/1");  -- :1938 control=MAKE_BINARY(COUNT)=1  -> 0
    r_u1 := shr(cU_0, cU_00H); chk(std_logic_vector(r_u1), "0", "shr U 0/00H");  -- :1938 control=MAKE_BINARY(COUNT)=001  -> 0
    r_u1 := shr(cU_0, cU_0X1); chk(std_logic_vector(r_u1), "X", "shr U 0/0X1");  -- :1938 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_u1 := shr(cU_0, cU_Z00); chk(std_logic_vector(r_u1), "X", "shr U 0/Z00");  -- :1938 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_u5 := shr(cU_01X0Z, cU_U); chk(std_logic_vector(r_u5), "XXXXX", "shr U 01X0Z/U");  -- :1938 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> XXXXX
    r_u5 := shr(cU_01X0Z, cU_0L1); chk(std_logic_vector(r_u5), "001X0", "shr U 01X0Z/0L1");  -- :1938 control=MAKE_BINARY(COUNT)=001  -> 001X0
    r_u5 := shr(cU_01X0Z, cU_10000); chk(std_logic_vector(r_u5), "00000", "shr U 01X0Z/10000");  -- :1938 control=MAKE_BINARY(COUNT)=10000  -> 00000
    r_s8 := shl(cS_10010110, cU_001); chk(std_logic_vector(r_s8), "00101100", "shl S 10010110/001");  -- :1908 control=MAKE_BINARY(COUNT)=001  -> 00101100
    r_s8 := shl(cS_10010110, cU_010); chk(std_logic_vector(r_s8), "01011000", "shl S 10010110/010");  -- :1908 control=MAKE_BINARY(COUNT)=010  -> 01011000
    r_s8 := shl(cS_10010110, cU_011); chk(std_logic_vector(r_s8), "10110000", "shl S 10010110/011");  -- :1908 control=MAKE_BINARY(COUNT)=011  -> 10110000
    r_s4 := shl(cS_0011_a, cU_111); chk(std_logic_vector(r_s4), "0000", "shl S 0011/111");  -- :1908 control=MAKE_BINARY(COUNT)=111  -> 0000
    r_s4 := shl(cS_0011, cU_1); chk(std_logic_vector(r_s4), "0110", "shl S 0011/1");  -- :1908 control=MAKE_BINARY(COUNT)=1  -> 0110
    r_s4 := shl(cS_0011, cU_00H); chk(std_logic_vector(r_s4), "0110", "shl S 0011/00H");  -- :1908 control=MAKE_BINARY(COUNT)=001  -> 0110
    r_s4 := shl(cS_1X01, cU_0X1); chk(std_logic_vector(r_s4), "XXXX", "shl S 1X01/0X1");  -- :1908 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_s4 := shl(cS_1X01, cU_Z00); chk(std_logic_vector(r_s4), "XXXX", "shl S 1X01/Z00");  -- :1908 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_s4 := shl(cS_1X01, cU_U); chk(std_logic_vector(r_s4), "XXXX", "shl S 1X01/U");  -- :1908 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> XXXX
    r_s4 := shl(cS_L100, cU_0L1); chk(std_logic_vector(r_s4), "1000", "shl S L100/0L1");  -- :1908 control=MAKE_BINARY(COUNT)=001  -> 1000
    r_s4 := shl(cS_L100, cU_10000); chk(std_logic_vector(r_s4), "0000", "shl S L100/10000");  -- :1908 control=MAKE_BINARY(COUNT)=10000  -> 0000
    r_s4 := shl(cS_L100, cU_000); chk(std_logic_vector(r_s4), "L100", "shl S L100/000");  -- :1908 control=MAKE_BINARY(COUNT)=000  -> L100
    r_s4 := shl(cS_H011, cU_001); chk(std_logic_vector(r_s4), "0110", "shl S H011/001");  -- :1908 control=MAKE_BINARY(COUNT)=001  -> 0110
    r_s4 := shl(cS_H011, cU_010); chk(std_logic_vector(r_s4), "1100", "shl S H011/010");  -- :1908 control=MAKE_BINARY(COUNT)=010  -> 1100
    r_s4 := shl(cS_H011, cU_011); chk(std_logic_vector(r_s4), "1000", "shl S H011/011");  -- :1908 control=MAKE_BINARY(COUNT)=011  -> 1000
    r_s1 := shl(cS_1, cU_111); chk(std_logic_vector(r_s1), "0", "shl S 1/111");  -- :1908 control=MAKE_BINARY(COUNT)=111  -> 0
    r_s1 := shl(cS_1, cU_1); chk(std_logic_vector(r_s1), "0", "shl S 1/1");  -- :1908 control=MAKE_BINARY(COUNT)=1  -> 0
    r_s1 := shl(cS_1, cU_00H); chk(std_logic_vector(r_s1), "0", "shl S 1/00H");  -- :1908 control=MAKE_BINARY(COUNT)=001  -> 0
    r_s1 := shl(cS_0, cU_0X1); chk(std_logic_vector(r_s1), "X", "shl S 0/0X1");  -- :1908 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_s1 := shl(cS_0, cU_Z00); chk(std_logic_vector(r_s1), "X", "shl S 0/Z00");  -- :1908 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_s1 := shl(cS_0, cU_U); chk(std_logic_vector(r_s1), "X", "shl S 0/U");  -- :1908 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> X
    r_s5 := shl(cS_01X0Z, cU_0L1); chk(std_logic_vector(r_s5), "1X0Z0", "shl S 01X0Z/0L1");  -- :1908 control=MAKE_BINARY(COUNT)=001  -> 1X0Z0
    r_s5 := shl(cS_01X0Z, cU_10000); chk(std_logic_vector(r_s5), "00000", "shl S 01X0Z/10000");  -- :1908 control=MAKE_BINARY(COUNT)=10000  -> 00000
    r_s5 := shl(cS_01X0Z, cU_000); chk(std_logic_vector(r_s5), "01X0Z", "shl S 01X0Z/000");  -- :1908 control=MAKE_BINARY(COUNT)=000  -> 01X0Z
    r_s8 := shr(cS_10010110, cU_001); chk(std_logic_vector(r_s8), "11001011", "shr S 10010110/001");  -- :1967 control=MAKE_BINARY(COUNT)=001  -> 11001011
    r_s8 := shr(cS_10010110, cU_010); chk(std_logic_vector(r_s8), "11100101", "shr S 10010110/010");  -- :1967 control=MAKE_BINARY(COUNT)=010  -> 11100101
    r_s8 := shr(cS_10010110, cU_011); chk(std_logic_vector(r_s8), "11110010", "shr S 10010110/011");  -- :1967 control=MAKE_BINARY(COUNT)=011  -> 11110010
    r_s4 := shr(cS_0011_a, cU_111); chk(std_logic_vector(r_s4), "0000", "shr S 0011/111");  -- :1967 control=MAKE_BINARY(COUNT)=111  -> 0000
    r_s4 := shr(cS_0011, cU_1); chk(std_logic_vector(r_s4), "0001", "shr S 0011/1");  -- :1967 control=MAKE_BINARY(COUNT)=1  -> 0001
    r_s4 := shr(cS_0011, cU_00H); chk(std_logic_vector(r_s4), "0001", "shr S 0011/00H");  -- :1967 control=MAKE_BINARY(COUNT)=001  -> 0001
    r_s4 := shr(cS_1X01, cU_0X1); chk(std_logic_vector(r_s4), "XXXX", "shr S 1X01/0X1");  -- :1967 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_s4 := shr(cS_1X01, cU_Z00); chk(std_logic_vector(r_s4), "XXXX", "shr S 1X01/Z00");  -- :1967 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_s4 := shr(cS_1X01, cU_U); chk(std_logic_vector(r_s4), "XXXX", "shr S 1X01/U");  -- :1967 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> XXXX
    r_s4 := shr(cS_L100, cU_0L1); chk(std_logic_vector(r_s4), "LL10", "shr S L100/0L1");  -- :1967 control=MAKE_BINARY(COUNT)=001  -> LL10
    r_s4 := shr(cS_L100, cU_10000); chk(std_logic_vector(r_s4), "LLLL", "shr S L100/10000");  -- :1967 control=MAKE_BINARY(COUNT)=10000  -> LLLL
    r_s4 := shr(cS_L100, cU_000); chk(std_logic_vector(r_s4), "L100", "shr S L100/000");  -- :1967 control=MAKE_BINARY(COUNT)=000  -> L100
    r_s4 := shr(cS_H011, cU_001); chk(std_logic_vector(r_s4), "HH01", "shr S H011/001");  -- :1967 control=MAKE_BINARY(COUNT)=001  -> HH01
    r_s4 := shr(cS_H011, cU_010); chk(std_logic_vector(r_s4), "HHH0", "shr S H011/010");  -- :1967 control=MAKE_BINARY(COUNT)=010  -> HHH0
    r_s4 := shr(cS_H011, cU_011); chk(std_logic_vector(r_s4), "HHHH", "shr S H011/011");  -- :1967 control=MAKE_BINARY(COUNT)=011  -> HHHH
    r_s1 := shr(cS_1, cU_111); chk(std_logic_vector(r_s1), "1", "shr S 1/111");  -- :1967 control=MAKE_BINARY(COUNT)=111  -> 1
    r_s1 := shr(cS_1, cU_1); chk(std_logic_vector(r_s1), "1", "shr S 1/1");  -- :1967 control=MAKE_BINARY(COUNT)=1  -> 1
    r_s1 := shr(cS_1, cU_00H); chk(std_logic_vector(r_s1), "1", "shr S 1/00H");  -- :1967 control=MAKE_BINARY(COUNT)=001  -> 1
    r_s1 := shr(cS_0, cU_0X1); chk(std_logic_vector(r_s1), "X", "shr S 0/0X1");  -- :1967 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_s1 := shr(cS_0, cU_Z00); chk(std_logic_vector(r_s1), "X", "shr S 0/Z00");  -- :1967 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_s1 := shr(cS_0, cU_U); chk(std_logic_vector(r_s1), "X", "shr S 0/U");  -- :1967 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> X
    r_s5 := shr(cS_01X0Z, cU_0L1); chk(std_logic_vector(r_s5), "001X0", "shr S 01X0Z/0L1");  -- :1967 control=MAKE_BINARY(COUNT)=001  -> 001X0
    r_s5 := shr(cS_01X0Z, cU_10000); chk(std_logic_vector(r_s5), "00000", "shr S 01X0Z/10000");  -- :1967 control=MAKE_BINARY(COUNT)=10000  -> 00000
    r_s5 := shr(cS_01X0Z, cU_000); chk(std_logic_vector(r_s5), "01X0Z", "shr S 01X0Z/000");  -- :1967 control=MAKE_BINARY(COUNT)=000  -> 01X0Z
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
