-- fsim: top=e2_audit_synopsys_arith_12(t) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys STD_LOGIC_ARITH CONV_INTEGER, CONV_UNSIGNED, CONV_SIGNED, CONV_STD_LOGIC_VECTOR, EXT, SXT (third_party/synopsys-ieee/std_logic_arith.vhdl :2001-2391), cases beyond e2_synopsys_arith_conversions:
-- a metavalue element reads as 0 in CONV_INTEGER (:2007-2069, :2071), but the sign element of a SIGNED reads as 0 when it is a metavalue; every CONV_* of a vector with any metavalue is all X (:2118-2243, :2291-2330);
-- INTEGER arguments wrap to SIZE bits (:2093-2203, :2264-2289), also beyond 32 bits; SIZE 1 keeps the low element; scalar arguments land in element 0 (:2160,:2246,:2332).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_12 is end entity;

architecture t of e2_audit_synopsys_arith_12 is
  constant cS_0110 : signed(3 downto 0) := "0110";
  constant cS_1 : signed(0 downto 0) := "1";
  constant cS_1010 : signed(3 downto 0) := "1010";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_1X1 : signed(2 downto 0) := "1X1";
  constant cS_H0L1 : signed(3 downto 0) := "H0L1";
  constant cS_L : signed(0 downto 0) := "L";
  constant cS_L1 : signed(1 downto 0) := "L1";
  constant cS_X01 : signed(2 downto 0) := "X01";
  constant cS_Z0 : signed(1 downto 0) := "Z0";
  constant cU_0110 : unsigned(3 downto 0) := "0110";
  constant cU_01X0 : unsigned(3 downto 0) := "01X0";
  constant cU_1 : unsigned(0 downto 0) := "1";
  constant cU_10000000 : unsigned(7 downto 0) := "10000000";
  constant cU_1010 : unsigned(3 downto 0) := "1010";
  constant cU_1111 : unsigned(3 downto 0) := "1111";
  constant cU_1X1 : unsigned(2 downto 0) := "1X1";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant cU_Z : unsigned(0 downto 0) := "Z";
  constant cV_01X0 : std_logic_vector(3 downto 0) := "01X0";
  constant cV_1010 : std_logic_vector(3 downto 0) := "1010";
  constant cV_H0L1 : std_logic_vector(3 downto 0) := "H0L1";
  constant cV_Z101 : std_logic_vector(3 downto 0) := "Z101";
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
    variable r_s3 : signed(2 downto 0);
    variable r_s4 : signed(3 downto 0);
    variable r_s5 : signed(4 downto 0);
    variable r_s9 : signed(8 downto 0);
    variable r_s33 : signed(32 downto 0);
    variable r_s40 : signed(39 downto 0);
    variable r_u1 : unsigned(0 downto 0);
    variable r_u3 : unsigned(2 downto 0);
    variable r_u4 : unsigned(3 downto 0);
    variable r_u5 : unsigned(4 downto 0);
    variable r_u9 : unsigned(8 downto 0);
    variable r_u40 : unsigned(39 downto 0);
    variable r_v1 : std_logic_vector(0 downto 0);
    variable r_v3 : std_logic_vector(2 downto 0);
    variable r_v4 : std_logic_vector(3 downto 0);
    variable r_v5 : std_logic_vector(4 downto 0);
    variable r_v7 : std_logic_vector(6 downto 0);
    variable r_v9 : std_logic_vector(8 downto 0);
    variable r_v33 : std_logic_vector(32 downto 0);
    variable r_v40 : std_logic_vector(39 downto 0);
  begin
    chkb(conv_integer(cU_0110) = 6, true, "conv_integer U 0110");  -- :2007 value 6 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cU_1111) = 15, true, "conv_integer U 1111");  -- :2007 value 15 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cU_1X1) = 5, true, "conv_integer U 1X1");  -- :2007 value 5 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cU_H0L1) = 9, true, "conv_integer U H0L1");  -- :2007 value 9 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cU_Z) = 0, true, "conv_integer U Z");  -- :2007 value 0 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cU_10000000) = 128, true, "conv_integer U 10000000");  -- :2007 value 128 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cS_0110) = 6, true, "conv_integer S 0110");  -- :2034 value 6 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cS_1111) = -1, true, "conv_integer S 1111");  -- :2034 value -1 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cS_1X1) = -3, true, "conv_integer S 1X1");  -- :2034 value -3 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cS_X01) = 1, true, "conv_integer S X01");  -- :2034 value 1 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cS_H0L1) = -7, true, "conv_integer S H0L1");  -- :2034 value -7 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cS_1) = -1, true, "conv_integer S 1");  -- :2034 value -1 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cS_L) = 0, true, "conv_integer S L");  -- :2034 value 0 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer('0') = 0, true, "conv_integer B 0");  -- :2071 tbl_BINARY -> 0 (X-class: 0 with warning)
    chkb(conv_integer('1') = 1, true, "conv_integer B 1");  -- :2071 tbl_BINARY -> 1 (X-class: 0 with warning)
    chkb(conv_integer('H') = 1, true, "conv_integer B H");  -- :2071 tbl_BINARY -> 1 (X-class: 0 with warning)
    chkb(conv_integer('L') = 0, true, "conv_integer B L");  -- :2071 tbl_BINARY -> 0 (X-class: 0 with warning)
    chkb(conv_integer('X') = 0, true, "conv_integer B X");  -- :2071 tbl_BINARY -> 0 (X-class: 0 with warning)
    chkb(conv_integer('Z') = 0, true, "conv_integer B Z");  -- :2071 tbl_BINARY -> 0 (X-class: 0 with warning)
    chkb(conv_integer('U') = 0, true, "conv_integer B U");  -- :2071 tbl_BINARY -> 0 (X-class: 0 with warning)
    chkb(conv_integer('W') = 0, true, "conv_integer B W");  -- :2071 tbl_BINARY -> 0 (X-class: 0 with warning)
    chkb(conv_integer('-') = 0, true, "conv_integer B -");  -- :2071 tbl_BINARY -> 0 (X-class: 0 with warning)
    chkb(conv_integer(0) = 0, true, "conv_integer I 0");  -- :2001 returns ARG
    chkb(conv_integer((-7)) = -7, true, "conv_integer I -7");  -- :2001 returns ARG
    chkb(conv_integer(2147483647) = 2147483647, true, "conv_integer I 2147483647");  -- :2001 returns ARG
    r_u1 := conv_unsigned(cU_0110, 1); chk(std_logic_vector(r_u1), "0", "conv_unsigned U 0110 1");  -- :2118 MAKE_BINARY then zero-extend/truncate to 1 -> 0
    r_s1 := conv_signed(cU_0110, 1); chk(std_logic_vector(r_s1), "0", "conv_signed U 0110 1");  -- :2205 MAKE_BINARY then zero-extend/truncate to 1 -> 0
    r_v1 := conv_std_logic_vector(cU_0110, 1); chk(r_v1, "0", "conv_std_logic_vector U 0110 1");  -- :2291 MAKE_BINARY then zero-extend/truncate to 1 -> 0
    r_u1 := conv_unsigned(cU_H0L1, 1); chk(std_logic_vector(r_u1), "1", "conv_unsigned U H0L1 1");  -- :2118 MAKE_BINARY then zero-extend/truncate to 1 -> 1
    r_s1 := conv_signed(cU_H0L1, 1); chk(std_logic_vector(r_s1), "1", "conv_signed U H0L1 1");  -- :2205 MAKE_BINARY then zero-extend/truncate to 1 -> 1
    r_v1 := conv_std_logic_vector(cU_H0L1, 1); chk(r_v1, "1", "conv_std_logic_vector U H0L1 1");  -- :2291 MAKE_BINARY then zero-extend/truncate to 1 -> 1
    r_u1 := conv_unsigned(cU_01X0, 1); chk(std_logic_vector(r_u1), "X", "conv_unsigned U 01X0 1");  -- :2118 MAKE_BINARY then zero-extend/truncate to 1 -> X
    r_s1 := conv_signed(cU_01X0, 1); chk(std_logic_vector(r_s1), "X", "conv_signed U 01X0 1");  -- :2205 MAKE_BINARY then zero-extend/truncate to 1 -> X
    r_v1 := conv_std_logic_vector(cU_01X0, 1); chk(r_v1, "X", "conv_std_logic_vector U 01X0 1");  -- :2291 MAKE_BINARY then zero-extend/truncate to 1 -> X
    r_u1 := conv_unsigned(cS_1010, 1); chk(std_logic_vector(r_u1), "0", "conv_unsigned S 1010 1");  -- :2139 MAKE_BINARY then sign-extend/truncate to 1 -> 0
    r_s1 := conv_signed(cS_1010, 1); chk(std_logic_vector(r_s1), "0", "conv_signed S 1010 1");  -- :2225 MAKE_BINARY then sign-extend/truncate to 1 -> 0
    r_v1 := conv_std_logic_vector(cS_1010, 1); chk(r_v1, "0", "conv_std_logic_vector S 1010 1");  -- :2311 MAKE_BINARY then sign-extend/truncate to 1 -> 0
    r_u1 := conv_unsigned(cS_L1, 1); chk(std_logic_vector(r_u1), "1", "conv_unsigned S L1 1");  -- :2139 MAKE_BINARY then sign-extend/truncate to 1 -> 1
    r_s1 := conv_signed(cS_L1, 1); chk(std_logic_vector(r_s1), "1", "conv_signed S L1 1");  -- :2225 MAKE_BINARY then sign-extend/truncate to 1 -> 1
    r_v1 := conv_std_logic_vector(cS_L1, 1); chk(r_v1, "1", "conv_std_logic_vector S L1 1");  -- :2311 MAKE_BINARY then sign-extend/truncate to 1 -> 1
    r_u1 := conv_unsigned(cS_Z0, 1); chk(std_logic_vector(r_u1), "X", "conv_unsigned S Z0 1");  -- :2139 MAKE_BINARY then sign-extend/truncate to 1 -> X
    r_s1 := conv_signed(cS_Z0, 1); chk(std_logic_vector(r_s1), "X", "conv_signed S Z0 1");  -- :2225 MAKE_BINARY then sign-extend/truncate to 1 -> X
    r_v1 := conv_std_logic_vector(cS_Z0, 1); chk(r_v1, "X", "conv_std_logic_vector S Z0 1");  -- :2311 MAKE_BINARY then sign-extend/truncate to 1 -> X
    r_u3 := conv_unsigned(cU_0110, 3); chk(std_logic_vector(r_u3), "110", "conv_unsigned U 0110 3");  -- :2118 MAKE_BINARY then zero-extend/truncate to 3 -> 110
    r_s3 := conv_signed(cU_0110, 3); chk(std_logic_vector(r_s3), "110", "conv_signed U 0110 3");  -- :2205 MAKE_BINARY then zero-extend/truncate to 3 -> 110
    r_v3 := conv_std_logic_vector(cU_0110, 3); chk(r_v3, "110", "conv_std_logic_vector U 0110 3");  -- :2291 MAKE_BINARY then zero-extend/truncate to 3 -> 110
    r_u3 := conv_unsigned(cU_H0L1, 3); chk(std_logic_vector(r_u3), "001", "conv_unsigned U H0L1 3");  -- :2118 MAKE_BINARY then zero-extend/truncate to 3 -> 001
    r_s3 := conv_signed(cU_H0L1, 3); chk(std_logic_vector(r_s3), "001", "conv_signed U H0L1 3");  -- :2205 MAKE_BINARY then zero-extend/truncate to 3 -> 001
    r_v3 := conv_std_logic_vector(cU_H0L1, 3); chk(r_v3, "001", "conv_std_logic_vector U H0L1 3");  -- :2291 MAKE_BINARY then zero-extend/truncate to 3 -> 001
    r_u3 := conv_unsigned(cU_01X0, 3); chk(std_logic_vector(r_u3), "XXX", "conv_unsigned U 01X0 3");  -- :2118 MAKE_BINARY then zero-extend/truncate to 3 -> XXX
    r_s3 := conv_signed(cU_01X0, 3); chk(std_logic_vector(r_s3), "XXX", "conv_signed U 01X0 3");  -- :2205 MAKE_BINARY then zero-extend/truncate to 3 -> XXX
    r_v3 := conv_std_logic_vector(cU_01X0, 3); chk(r_v3, "XXX", "conv_std_logic_vector U 01X0 3");  -- :2291 MAKE_BINARY then zero-extend/truncate to 3 -> XXX
    r_u3 := conv_unsigned(cS_1010, 3); chk(std_logic_vector(r_u3), "010", "conv_unsigned S 1010 3");  -- :2139 MAKE_BINARY then sign-extend/truncate to 3 -> 010
    r_s3 := conv_signed(cS_1010, 3); chk(std_logic_vector(r_s3), "010", "conv_signed S 1010 3");  -- :2225 MAKE_BINARY then sign-extend/truncate to 3 -> 010
    r_v3 := conv_std_logic_vector(cS_1010, 3); chk(r_v3, "010", "conv_std_logic_vector S 1010 3");  -- :2311 MAKE_BINARY then sign-extend/truncate to 3 -> 010
    r_u3 := conv_unsigned(cS_L1, 3); chk(std_logic_vector(r_u3), "001", "conv_unsigned S L1 3");  -- :2139 MAKE_BINARY then sign-extend/truncate to 3 -> 001
    r_s3 := conv_signed(cS_L1, 3); chk(std_logic_vector(r_s3), "001", "conv_signed S L1 3");  -- :2225 MAKE_BINARY then sign-extend/truncate to 3 -> 001
    r_v3 := conv_std_logic_vector(cS_L1, 3); chk(r_v3, "001", "conv_std_logic_vector S L1 3");  -- :2311 MAKE_BINARY then sign-extend/truncate to 3 -> 001
    r_u3 := conv_unsigned(cS_Z0, 3); chk(std_logic_vector(r_u3), "XXX", "conv_unsigned S Z0 3");  -- :2139 MAKE_BINARY then sign-extend/truncate to 3 -> XXX
    r_s3 := conv_signed(cS_Z0, 3); chk(std_logic_vector(r_s3), "XXX", "conv_signed S Z0 3");  -- :2225 MAKE_BINARY then sign-extend/truncate to 3 -> XXX
    r_v3 := conv_std_logic_vector(cS_Z0, 3); chk(r_v3, "XXX", "conv_std_logic_vector S Z0 3");  -- :2311 MAKE_BINARY then sign-extend/truncate to 3 -> XXX
    r_u4 := conv_unsigned(cU_0110, 4); chk(std_logic_vector(r_u4), "0110", "conv_unsigned U 0110 4");  -- :2118 MAKE_BINARY then zero-extend/truncate to 4 -> 0110
    r_s4 := conv_signed(cU_0110, 4); chk(std_logic_vector(r_s4), "0110", "conv_signed U 0110 4");  -- :2205 MAKE_BINARY then zero-extend/truncate to 4 -> 0110
    r_v4 := conv_std_logic_vector(cU_0110, 4); chk(r_v4, "0110", "conv_std_logic_vector U 0110 4");  -- :2291 MAKE_BINARY then zero-extend/truncate to 4 -> 0110
    r_u4 := conv_unsigned(cU_H0L1, 4); chk(std_logic_vector(r_u4), "1001", "conv_unsigned U H0L1 4");  -- :2118 MAKE_BINARY then zero-extend/truncate to 4 -> 1001
    r_s4 := conv_signed(cU_H0L1, 4); chk(std_logic_vector(r_s4), "1001", "conv_signed U H0L1 4");  -- :2205 MAKE_BINARY then zero-extend/truncate to 4 -> 1001
    r_v4 := conv_std_logic_vector(cU_H0L1, 4); chk(r_v4, "1001", "conv_std_logic_vector U H0L1 4");  -- :2291 MAKE_BINARY then zero-extend/truncate to 4 -> 1001
    r_u4 := conv_unsigned(cU_01X0, 4); chk(std_logic_vector(r_u4), "XXXX", "conv_unsigned U 01X0 4");  -- :2118 MAKE_BINARY then zero-extend/truncate to 4 -> XXXX
    r_s4 := conv_signed(cU_01X0, 4); chk(std_logic_vector(r_s4), "XXXX", "conv_signed U 01X0 4");  -- :2205 MAKE_BINARY then zero-extend/truncate to 4 -> XXXX
    r_v4 := conv_std_logic_vector(cU_01X0, 4); chk(r_v4, "XXXX", "conv_std_logic_vector U 01X0 4");  -- :2291 MAKE_BINARY then zero-extend/truncate to 4 -> XXXX
    r_u4 := conv_unsigned(cS_1010, 4); chk(std_logic_vector(r_u4), "1010", "conv_unsigned S 1010 4");  -- :2139 MAKE_BINARY then sign-extend/truncate to 4 -> 1010
    r_s4 := conv_signed(cS_1010, 4); chk(std_logic_vector(r_s4), "1010", "conv_signed S 1010 4");  -- :2225 MAKE_BINARY then sign-extend/truncate to 4 -> 1010
    r_v4 := conv_std_logic_vector(cS_1010, 4); chk(r_v4, "1010", "conv_std_logic_vector S 1010 4");  -- :2311 MAKE_BINARY then sign-extend/truncate to 4 -> 1010
    r_u4 := conv_unsigned(cS_L1, 4); chk(std_logic_vector(r_u4), "0001", "conv_unsigned S L1 4");  -- :2139 MAKE_BINARY then sign-extend/truncate to 4 -> 0001
    r_s4 := conv_signed(cS_L1, 4); chk(std_logic_vector(r_s4), "0001", "conv_signed S L1 4");  -- :2225 MAKE_BINARY then sign-extend/truncate to 4 -> 0001
    r_v4 := conv_std_logic_vector(cS_L1, 4); chk(r_v4, "0001", "conv_std_logic_vector S L1 4");  -- :2311 MAKE_BINARY then sign-extend/truncate to 4 -> 0001
    r_u4 := conv_unsigned(cS_Z0, 4); chk(std_logic_vector(r_u4), "XXXX", "conv_unsigned S Z0 4");  -- :2139 MAKE_BINARY then sign-extend/truncate to 4 -> XXXX
    r_s4 := conv_signed(cS_Z0, 4); chk(std_logic_vector(r_s4), "XXXX", "conv_signed S Z0 4");  -- :2225 MAKE_BINARY then sign-extend/truncate to 4 -> XXXX
    r_v4 := conv_std_logic_vector(cS_Z0, 4); chk(r_v4, "XXXX", "conv_std_logic_vector S Z0 4");  -- :2311 MAKE_BINARY then sign-extend/truncate to 4 -> XXXX
    r_u9 := conv_unsigned(cU_0110, 9); chk(std_logic_vector(r_u9), "000000110", "conv_unsigned U 0110 9");  -- :2118 MAKE_BINARY then zero-extend/truncate to 9 -> 000000110
    r_s9 := conv_signed(cU_0110, 9); chk(std_logic_vector(r_s9), "000000110", "conv_signed U 0110 9");  -- :2205 MAKE_BINARY then zero-extend/truncate to 9 -> 000000110
    r_v9 := conv_std_logic_vector(cU_0110, 9); chk(r_v9, "000000110", "conv_std_logic_vector U 0110 9");  -- :2291 MAKE_BINARY then zero-extend/truncate to 9 -> 000000110
    r_u9 := conv_unsigned(cU_H0L1, 9); chk(std_logic_vector(r_u9), "000001001", "conv_unsigned U H0L1 9");  -- :2118 MAKE_BINARY then zero-extend/truncate to 9 -> 000001001
    r_s9 := conv_signed(cU_H0L1, 9); chk(std_logic_vector(r_s9), "000001001", "conv_signed U H0L1 9");  -- :2205 MAKE_BINARY then zero-extend/truncate to 9 -> 000001001
    r_v9 := conv_std_logic_vector(cU_H0L1, 9); chk(r_v9, "000001001", "conv_std_logic_vector U H0L1 9");  -- :2291 MAKE_BINARY then zero-extend/truncate to 9 -> 000001001
    r_u9 := conv_unsigned(cU_01X0, 9); chk(std_logic_vector(r_u9), "XXXXXXXXX", "conv_unsigned U 01X0 9");  -- :2118 MAKE_BINARY then zero-extend/truncate to 9 -> XXXXXXXXX
    r_s9 := conv_signed(cU_01X0, 9); chk(std_logic_vector(r_s9), "XXXXXXXXX", "conv_signed U 01X0 9");  -- :2205 MAKE_BINARY then zero-extend/truncate to 9 -> XXXXXXXXX
    r_v9 := conv_std_logic_vector(cU_01X0, 9); chk(r_v9, "XXXXXXXXX", "conv_std_logic_vector U 01X0 9");  -- :2291 MAKE_BINARY then zero-extend/truncate to 9 -> XXXXXXXXX
    r_u9 := conv_unsigned(cS_1010, 9); chk(std_logic_vector(r_u9), "111111010", "conv_unsigned S 1010 9");  -- :2139 MAKE_BINARY then sign-extend/truncate to 9 -> 111111010
    r_s9 := conv_signed(cS_1010, 9); chk(std_logic_vector(r_s9), "111111010", "conv_signed S 1010 9");  -- :2225 MAKE_BINARY then sign-extend/truncate to 9 -> 111111010
    r_v9 := conv_std_logic_vector(cS_1010, 9); chk(r_v9, "111111010", "conv_std_logic_vector S 1010 9");  -- :2311 MAKE_BINARY then sign-extend/truncate to 9 -> 111111010
    r_u9 := conv_unsigned(cS_L1, 9); chk(std_logic_vector(r_u9), "000000001", "conv_unsigned S L1 9");  -- :2139 MAKE_BINARY then sign-extend/truncate to 9 -> 000000001
    r_s9 := conv_signed(cS_L1, 9); chk(std_logic_vector(r_s9), "000000001", "conv_signed S L1 9");  -- :2225 MAKE_BINARY then sign-extend/truncate to 9 -> 000000001
    r_v9 := conv_std_logic_vector(cS_L1, 9); chk(r_v9, "000000001", "conv_std_logic_vector S L1 9");  -- :2311 MAKE_BINARY then sign-extend/truncate to 9 -> 000000001
    r_u9 := conv_unsigned(cS_Z0, 9); chk(std_logic_vector(r_u9), "XXXXXXXXX", "conv_unsigned S Z0 9");  -- :2139 MAKE_BINARY then sign-extend/truncate to 9 -> XXXXXXXXX
    r_s9 := conv_signed(cS_Z0, 9); chk(std_logic_vector(r_s9), "XXXXXXXXX", "conv_signed S Z0 9");  -- :2225 MAKE_BINARY then sign-extend/truncate to 9 -> XXXXXXXXX
    r_v9 := conv_std_logic_vector(cS_Z0, 9); chk(r_v9, "XXXXXXXXX", "conv_std_logic_vector S Z0 9");  -- :2311 MAKE_BINARY then sign-extend/truncate to 9 -> XXXXXXXXX
    r_u1 := conv_unsigned(5, 1); chk(std_logic_vector(r_u1), "1", "conv_unsigned I 5 1");  -- :2093 two's complement of 5, 1 bits (ASR loop) -> 1
    r_s1 := conv_signed(5, 1); chk(std_logic_vector(r_s1), "1", "conv_signed I 5 1");  -- :2178 two's complement of 5, 1 bits (ASR loop) -> 1
    r_v1 := conv_std_logic_vector(5, 1); chk(r_v1, "1", "conv_std_logic_vector I 5 1");  -- :2264 two's complement of 5, 1 bits (ASR loop) -> 1
    r_u1 := conv_unsigned((-5), 1); chk(std_logic_vector(r_u1), "1", "conv_unsigned I -5 1");  -- :2093 two's complement of -5, 1 bits (ASR loop) -> 1
    r_s1 := conv_signed((-5), 1); chk(std_logic_vector(r_s1), "1", "conv_signed I -5 1");  -- :2178 two's complement of -5, 1 bits (ASR loop) -> 1
    r_v1 := conv_std_logic_vector((-5), 1); chk(r_v1, "1", "conv_std_logic_vector I -5 1");  -- :2264 two's complement of -5, 1 bits (ASR loop) -> 1
    r_u1 := conv_unsigned((-1), 1); chk(std_logic_vector(r_u1), "1", "conv_unsigned I -1 1");  -- :2093 two's complement of -1, 1 bits (ASR loop) -> 1
    r_s1 := conv_signed((-1), 1); chk(std_logic_vector(r_s1), "1", "conv_signed I -1 1");  -- :2178 two's complement of -1, 1 bits (ASR loop) -> 1
    r_v1 := conv_std_logic_vector((-1), 1); chk(r_v1, "1", "conv_std_logic_vector I -1 1");  -- :2264 two's complement of -1, 1 bits (ASR loop) -> 1
    r_u1 := conv_unsigned(0, 1); chk(std_logic_vector(r_u1), "0", "conv_unsigned I 0 1");  -- :2093 two's complement of 0, 1 bits (ASR loop) -> 0
    r_s1 := conv_signed(0, 1); chk(std_logic_vector(r_s1), "0", "conv_signed I 0 1");  -- :2178 two's complement of 0, 1 bits (ASR loop) -> 0
    r_v1 := conv_std_logic_vector(0, 1); chk(r_v1, "0", "conv_std_logic_vector I 0 1");  -- :2264 two's complement of 0, 1 bits (ASR loop) -> 0
    r_u5 := conv_unsigned(5, 5); chk(std_logic_vector(r_u5), "00101", "conv_unsigned I 5 5");  -- :2093 two's complement of 5, 5 bits (ASR loop) -> 00101
    r_s5 := conv_signed(5, 5); chk(std_logic_vector(r_s5), "00101", "conv_signed I 5 5");  -- :2178 two's complement of 5, 5 bits (ASR loop) -> 00101
    r_v5 := conv_std_logic_vector(5, 5); chk(r_v5, "00101", "conv_std_logic_vector I 5 5");  -- :2264 two's complement of 5, 5 bits (ASR loop) -> 00101
    r_u5 := conv_unsigned((-5), 5); chk(std_logic_vector(r_u5), "11011", "conv_unsigned I -5 5");  -- :2093 two's complement of -5, 5 bits (ASR loop) -> 11011
    r_s5 := conv_signed((-5), 5); chk(std_logic_vector(r_s5), "11011", "conv_signed I -5 5");  -- :2178 two's complement of -5, 5 bits (ASR loop) -> 11011
    r_v5 := conv_std_logic_vector((-5), 5); chk(r_v5, "11011", "conv_std_logic_vector I -5 5");  -- :2264 two's complement of -5, 5 bits (ASR loop) -> 11011
    r_u5 := conv_unsigned((-1), 5); chk(std_logic_vector(r_u5), "11111", "conv_unsigned I -1 5");  -- :2093 two's complement of -1, 5 bits (ASR loop) -> 11111
    r_s5 := conv_signed((-1), 5); chk(std_logic_vector(r_s5), "11111", "conv_signed I -1 5");  -- :2178 two's complement of -1, 5 bits (ASR loop) -> 11111
    r_v5 := conv_std_logic_vector((-1), 5); chk(r_v5, "11111", "conv_std_logic_vector I -1 5");  -- :2264 two's complement of -1, 5 bits (ASR loop) -> 11111
    r_u5 := conv_unsigned(0, 5); chk(std_logic_vector(r_u5), "00000", "conv_unsigned I 0 5");  -- :2093 two's complement of 0, 5 bits (ASR loop) -> 00000
    r_s5 := conv_signed(0, 5); chk(std_logic_vector(r_s5), "00000", "conv_signed I 0 5");  -- :2178 two's complement of 0, 5 bits (ASR loop) -> 00000
    r_v5 := conv_std_logic_vector(0, 5); chk(r_v5, "00000", "conv_std_logic_vector I 0 5");  -- :2264 two's complement of 0, 5 bits (ASR loop) -> 00000
    r_u40 := conv_unsigned(5, 40); chk(std_logic_vector(r_u40), "0000000000000000000000000000000000000101", "conv_unsigned I 5 40");  -- :2093 two's complement of 5, 40 bits (ASR loop) -> 0000000000000000000000000000000000000101
    r_s40 := conv_signed(5, 40); chk(std_logic_vector(r_s40), "0000000000000000000000000000000000000101", "conv_signed I 5 40");  -- :2178 two's complement of 5, 40 bits (ASR loop) -> 0000000000000000000000000000000000000101
    r_v40 := conv_std_logic_vector(5, 40); chk(r_v40, "0000000000000000000000000000000000000101", "conv_std_logic_vector I 5 40");  -- :2264 two's complement of 5, 40 bits (ASR loop) -> 0000000000000000000000000000000000000101
    r_u40 := conv_unsigned((-5), 40); chk(std_logic_vector(r_u40), "1111111111111111111111111111111111111011", "conv_unsigned I -5 40");  -- :2093 two's complement of -5, 40 bits (ASR loop) -> 1111111111111111111111111111111111111011
    r_s40 := conv_signed((-5), 40); chk(std_logic_vector(r_s40), "1111111111111111111111111111111111111011", "conv_signed I -5 40");  -- :2178 two's complement of -5, 40 bits (ASR loop) -> 1111111111111111111111111111111111111011
    r_v40 := conv_std_logic_vector((-5), 40); chk(r_v40, "1111111111111111111111111111111111111011", "conv_std_logic_vector I -5 40");  -- :2264 two's complement of -5, 40 bits (ASR loop) -> 1111111111111111111111111111111111111011
    r_u40 := conv_unsigned((-1), 40); chk(std_logic_vector(r_u40), "1111111111111111111111111111111111111111", "conv_unsigned I -1 40");  -- :2093 two's complement of -1, 40 bits (ASR loop) -> 1111111111111111111111111111111111111111
    r_s40 := conv_signed((-1), 40); chk(std_logic_vector(r_s40), "1111111111111111111111111111111111111111", "conv_signed I -1 40");  -- :2178 two's complement of -1, 40 bits (ASR loop) -> 1111111111111111111111111111111111111111
    r_v40 := conv_std_logic_vector((-1), 40); chk(r_v40, "1111111111111111111111111111111111111111", "conv_std_logic_vector I -1 40");  -- :2264 two's complement of -1, 40 bits (ASR loop) -> 1111111111111111111111111111111111111111
    r_u40 := conv_unsigned(0, 40); chk(std_logic_vector(r_u40), "0000000000000000000000000000000000000000", "conv_unsigned I 0 40");  -- :2093 two's complement of 0, 40 bits (ASR loop) -> 0000000000000000000000000000000000000000
    r_s40 := conv_signed(0, 40); chk(std_logic_vector(r_s40), "0000000000000000000000000000000000000000", "conv_signed I 0 40");  -- :2178 two's complement of 0, 40 bits (ASR loop) -> 0000000000000000000000000000000000000000
    r_v40 := conv_std_logic_vector(0, 40); chk(r_v40, "0000000000000000000000000000000000000000", "conv_std_logic_vector I 0 40");  -- :2264 two's complement of 0, 40 bits (ASR loop) -> 0000000000000000000000000000000000000000
    r_v33 := conv_std_logic_vector(integer'low, 33); chk(r_v33, "110000000000000000000000000000000", "conv_std_logic_vector integer low :2264");  -- :2264-2289 integer'low branch (temp/2 :2283): 31 zeros then ones
    r_s33 := conv_signed(integer'low, 33); chk(std_logic_vector(r_s33), "110000000000000000000000000000000", "conv_signed integer low");  -- :2178-2203 integer'low branch (:2196)
    r_u1 := conv_unsigned('0', 1); chk(std_logic_vector(r_u1), "0", "conv_unsigned B 0 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 0
    r_s1 := conv_signed('0', 1); chk(std_logic_vector(r_s1), "0", "conv_signed B 0 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 0
    r_v1 := conv_std_logic_vector('0', 1); chk(r_v1, "0", "conv_std_logic_vector B 0 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 0
    r_u3 := conv_unsigned('0', 3); chk(std_logic_vector(r_u3), "000", "conv_unsigned B 0 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 000
    r_s3 := conv_signed('0', 3); chk(std_logic_vector(r_s3), "000", "conv_signed B 0 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 000
    r_v3 := conv_std_logic_vector('0', 3); chk(r_v3, "000", "conv_std_logic_vector B 0 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 000
    r_u1 := conv_unsigned('1', 1); chk(std_logic_vector(r_u1), "1", "conv_unsigned B 1 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 1
    r_s1 := conv_signed('1', 1); chk(std_logic_vector(r_s1), "1", "conv_signed B 1 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 1
    r_v1 := conv_std_logic_vector('1', 1); chk(r_v1, "1", "conv_std_logic_vector B 1 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 1
    r_u3 := conv_unsigned('1', 3); chk(std_logic_vector(r_u3), "001", "conv_unsigned B 1 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 001
    r_s3 := conv_signed('1', 3); chk(std_logic_vector(r_s3), "001", "conv_signed B 1 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 001
    r_v3 := conv_std_logic_vector('1', 3); chk(r_v3, "001", "conv_std_logic_vector B 1 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 001
    r_u1 := conv_unsigned('H', 1); chk(std_logic_vector(r_u1), "1", "conv_unsigned B H 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 1
    r_s1 := conv_signed('H', 1); chk(std_logic_vector(r_s1), "1", "conv_signed B H 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 1
    r_v1 := conv_std_logic_vector('H', 1); chk(r_v1, "1", "conv_std_logic_vector B H 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 1
    r_u3 := conv_unsigned('H', 3); chk(std_logic_vector(r_u3), "001", "conv_unsigned B H 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 001
    r_s3 := conv_signed('H', 3); chk(std_logic_vector(r_s3), "001", "conv_signed B H 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 001
    r_v3 := conv_std_logic_vector('H', 3); chk(r_v3, "001", "conv_std_logic_vector B H 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 001
    r_u1 := conv_unsigned('L', 1); chk(std_logic_vector(r_u1), "0", "conv_unsigned B L 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 0
    r_s1 := conv_signed('L', 1); chk(std_logic_vector(r_s1), "0", "conv_signed B L 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 0
    r_v1 := conv_std_logic_vector('L', 1); chk(r_v1, "0", "conv_std_logic_vector B L 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 0
    r_u3 := conv_unsigned('L', 3); chk(std_logic_vector(r_u3), "000", "conv_unsigned B L 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 000
    r_s3 := conv_signed('L', 3); chk(std_logic_vector(r_s3), "000", "conv_signed B L 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 000
    r_v3 := conv_std_logic_vector('L', 3); chk(r_v3, "000", "conv_std_logic_vector B L 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 000
    r_u1 := conv_unsigned('X', 1); chk(std_logic_vector(r_u1), "X", "conv_unsigned B X 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_s1 := conv_signed('X', 1); chk(std_logic_vector(r_s1), "X", "conv_signed B X 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_v1 := conv_std_logic_vector('X', 1); chk(r_v1, "X", "conv_std_logic_vector B X 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_u3 := conv_unsigned('X', 3); chk(std_logic_vector(r_u3), "XXX", "conv_unsigned B X 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_s3 := conv_signed('X', 3); chk(std_logic_vector(r_s3), "XXX", "conv_signed B X 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_v3 := conv_std_logic_vector('X', 3); chk(r_v3, "XXX", "conv_std_logic_vector B X 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_u1 := conv_unsigned('Z', 1); chk(std_logic_vector(r_u1), "X", "conv_unsigned B Z 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_s1 := conv_signed('Z', 1); chk(std_logic_vector(r_s1), "X", "conv_signed B Z 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_v1 := conv_std_logic_vector('Z', 1); chk(r_v1, "X", "conv_std_logic_vector B Z 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_u3 := conv_unsigned('Z', 3); chk(std_logic_vector(r_u3), "XXX", "conv_unsigned B Z 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_s3 := conv_signed('Z', 3); chk(std_logic_vector(r_s3), "XXX", "conv_signed B Z 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_v3 := conv_std_logic_vector('Z', 3); chk(r_v3, "XXX", "conv_std_logic_vector B Z 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_u1 := conv_unsigned('U', 1); chk(std_logic_vector(r_u1), "X", "conv_unsigned B U 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_s1 := conv_signed('U', 1); chk(std_logic_vector(r_s1), "X", "conv_signed B U 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_v1 := conv_std_logic_vector('U', 1); chk(r_v1, "X", "conv_std_logic_vector B U 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_u3 := conv_unsigned('U', 3); chk(std_logic_vector(r_u3), "XXX", "conv_unsigned B U 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_s3 := conv_signed('U', 3); chk(std_logic_vector(r_s3), "XXX", "conv_signed B U 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_v3 := conv_std_logic_vector('U', 3); chk(r_v3, "XXX", "conv_std_logic_vector B U 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_u1 := conv_unsigned('W', 1); chk(std_logic_vector(r_u1), "X", "conv_unsigned B W 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_s1 := conv_signed('W', 1); chk(std_logic_vector(r_s1), "X", "conv_signed B W 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_v1 := conv_std_logic_vector('W', 1); chk(r_v1, "X", "conv_std_logic_vector B W 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_u3 := conv_unsigned('W', 3); chk(std_logic_vector(r_u3), "XXX", "conv_unsigned B W 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_s3 := conv_signed('W', 3); chk(std_logic_vector(r_s3), "XXX", "conv_signed B W 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_v3 := conv_std_logic_vector('W', 3); chk(r_v3, "XXX", "conv_std_logic_vector B W 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_u1 := conv_unsigned('-', 1); chk(std_logic_vector(r_u1), "X", "conv_unsigned B - 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_s1 := conv_signed('-', 1); chk(std_logic_vector(r_s1), "X", "conv_signed B - 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_v1 := conv_std_logic_vector('-', 1); chk(r_v1, "X", "conv_std_logic_vector B - 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_u3 := conv_unsigned('-', 3); chk(std_logic_vector(r_u3), "XXX", "conv_unsigned B - 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_s3 := conv_signed('-', 3); chk(std_logic_vector(r_s3), "XXX", "conv_signed B - 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_v3 := conv_std_logic_vector('-', 3); chk(r_v3, "XXX", "conv_std_logic_vector B - 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_v1 := ext(cV_1010, 1); chk(r_v1, "0", "ext 1010 1");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 1 -> 0
    r_v1 := sxt(cV_1010, 1); chk(r_v1, "0", "sxt 1010 1");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 1 -> 0
    r_v4 := ext(cV_1010, 4); chk(r_v4, "1010", "ext 1010 4");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 4 -> 1010
    r_v4 := sxt(cV_1010, 4); chk(r_v4, "1010", "sxt 1010 4");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 4 -> 1010
    r_v7 := ext(cV_1010, 7); chk(r_v7, "0001010", "ext 1010 7");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 7 -> 0001010
    r_v7 := sxt(cV_1010, 7); chk(r_v7, "1111010", "sxt 1010 7");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 7 -> 1111010
    r_v1 := ext(cV_H0L1, 1); chk(r_v1, "1", "ext H0L1 1");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 1 -> 1
    r_v1 := sxt(cV_H0L1, 1); chk(r_v1, "1", "sxt H0L1 1");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 1 -> 1
    r_v4 := ext(cV_H0L1, 4); chk(r_v4, "1001", "ext H0L1 4");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 4 -> 1001
    r_v4 := sxt(cV_H0L1, 4); chk(r_v4, "1001", "sxt H0L1 4");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 4 -> 1001
    r_v7 := ext(cV_H0L1, 7); chk(r_v7, "0001001", "ext H0L1 7");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 7 -> 0001001
    r_v7 := sxt(cV_H0L1, 7); chk(r_v7, "1111001", "sxt H0L1 7");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 7 -> 1111001
    r_v1 := ext(cV_01X0, 1); chk(r_v1, "X", "ext 01X0 1");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 1 -> X
    r_v1 := sxt(cV_01X0, 1); chk(r_v1, "X", "sxt 01X0 1");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 1 -> X
    r_v4 := ext(cV_01X0, 4); chk(r_v4, "XXXX", "ext 01X0 4");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 4 -> XXXX
    r_v4 := sxt(cV_01X0, 4); chk(r_v4, "XXXX", "sxt 01X0 4");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 4 -> XXXX
    r_v7 := ext(cV_01X0, 7); chk(r_v7, "XXXXXXX", "ext 01X0 7");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 7 -> XXXXXXX
    r_v7 := sxt(cV_01X0, 7); chk(r_v7, "XXXXXXX", "sxt 01X0 7");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 7 -> XXXXXXX
    r_v1 := ext(cV_Z101, 1); chk(r_v1, "X", "ext Z101 1");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 1 -> X
    r_v1 := sxt(cV_Z101, 1); chk(r_v1, "X", "sxt Z101 1");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 1 -> X
    r_v4 := ext(cV_Z101, 4); chk(r_v4, "XXXX", "ext Z101 4");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 4 -> XXXX
    r_v4 := sxt(cV_Z101, 4); chk(r_v4, "XXXX", "sxt Z101 4");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 4 -> XXXX
    r_v7 := ext(cV_Z101, 7); chk(r_v7, "XXXXXXX", "ext Z101 7");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 7 -> XXXXXXX
    r_v7 := sxt(cV_Z101, 7); chk(r_v7, "XXXXXXX", "sxt Z101 7");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 7 -> XXXXXXX
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
