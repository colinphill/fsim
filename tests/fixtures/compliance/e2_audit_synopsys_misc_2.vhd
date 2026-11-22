-- fsim: top=e2_audit_synopsys_misc_2(test) std=1993
-- SPDX-License-Identifier: Apache-2.0
--
-- BD2 E2 D-a2 audit: Synopsys STD_LOGIC_SIGNED (vendored
-- third_party/synopsys-ieee/std_logic_signed.vhdl, wrappers over the
-- std_logic_arith bodies).  Audited: + - * unary + unary - ABS, < <= > >= = /=
-- (vector/vector, vector/integer, integer/vector), SHL, SHR, CONV_INTEGER.
-- Citations  S:<line>  = std_logic_signed.vhdl,  A:<line> = std_logic_arith.vhdl.
-- Operands are read as SIGNED: CONV_SIGNED(SIGNED,n) sign-extends (A:2225-2243);
-- CONV_SIGNED(INTEGER,n) keeps the low n bits of the two's complement (A:2178-2203),
-- so an integer outside the vector range wraps (comparisons use L'length bits:
-- A:1437-1444, A:1601-1609).  Any of U X Z W - in an arithmetic operand makes the
-- converted operand all 'X' (MAKE_BINARY A:233-243); L and H count as 0 and 1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;
use ieee.std_logic_signed.all;
entity e2_audit_synopsys_misc_2 is
end entity;

architecture test of e2_audit_synopsys_misc_2 is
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
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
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
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cb(got : boolean; exp : boolean; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_2: " & nm & " got " & boolean'image(got) & " expected " & boolean'image(exp) severity error;
    end if;
  end procedure;
  procedure ci(got : integer; exp : integer; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_2: " & nm & " got " & integer'image(got) & " expected " & integer'image(exp) severity error;
    end if;
  end procedure;
begin
  process
  begin

    -- ---- "+" vector,vector (S:104-110 -> A:681-688 plus A:518-540 (CONV_SIGNED(L,len), CONV_SIGNED(R,len)), len = max)
    cv8(v("01100100") + v("01100100"), "11001000", "add 100+100 wraps to -56");
    cv8(v("11111111") + v("11111111"), "11111110", "add -1 + -1 = -2");
    cv8(v("1111") + v("00000001"), "00000000", "add sign-extended 4-bit -1 + 1 (A:2225-2243)");
    cv4(v("0111") + v("0001"), "1000", "add 4-bit 7+1 wraps to -8, length 4");
    cv8(v("10000000") + v("10000000"), "00000000", "add -128 + -128 wraps to 0");
    -- ---- "+" vector,integer (S:113-119 -> A:733-740: length = L'length)
    cv8(v("11111111") + 1, "00000000", "add -1 + 1");
    cv8(v("01111111") + 1, "10000000", "add 127+1 wraps");
    cv8(v("10000000") + (-1), "01111111", "add -128 + -1 wraps");
    cv8(v("00000000") + 300, "00101100", "add 0 + 300: CONV_SIGNED(300,8) = 44 (A:2178-2203)");
    cv8(v("00000000") + (-200), "00111000", "add 0 + -200: CONV_SIGNED(-200,8) = 56");
    -- ---- "+" integer,vector (S:121-127 -> A:742-749)
    cv8(5 + v("11111110"), "00000011", "add 5 + -2 = 3");
    -- ---- "-" (S:145-185 -> A:489-512 minus over CONV_SIGNED operands, A:900-1135 overloads)
    cv8(v("00000101") - v("00000111"), "11111110", "sub 5-7 = -2");
    cv8(v("0101") - v("00000111"), "11111110", "sub sign-extended 4-bit 5 - 7");
    cv8(v("11111000") - v("0011"), "11110101", "sub -8 - 3 = -11");
    cv8(v("00000000") - v("10000000"), "10000000", "sub 0 - (-128) wraps to -128");
    cv8(v("10000000") - 1, "01111111", "sub -128 - 1 wraps to 127");
    cv8(3 - v("00000101"), "11111110", "sub 3-5 = -2");
    cv8(v("00000101") - v("0000000X"), "XXXXXXXX", "sub with X -> all X (A:2225-2243 CONV_SIGNED, A:489-500 minus)");
    -- ---- unary + / unary - (S:186-200 -> A:1193-1199 identity; A:1201-1207 0 - L)
    cv8(+v("10100101"), "10100101", "unary plus");
    cv8(-v("00000001"), "11111111", "neg 1 = -1");
    cv8(-v("11111111"), "00000001", "neg -1 = 1");
    cv8(-v("10000000"), "10000000", "neg -128 wraps to -128");
    cv8(-v("00000000"), "00000000", "neg 0");
    cv8(-v("0000000X"), "XXXXXXXX", "neg with X -> all X");
    -- ---- ABS (S:202-208 -> A:1209-1217: sign '0' or 'L' returns L unchanged, else 0 - L)
    cv8(abs v("11111111"), "00000001", "abs -1");
    cv8(abs v("11111000"), "00001000", "abs -8");
    cv8(abs v("10000000"), "10000000", "abs -128 wraps (0 - L)");
    cv8(abs v("01111111"), "01111111", "abs 127 unchanged");
    cv8(abs v("0000000X"), "0000000X", "abs with sign '0': L returned unchanged, X kept (A:1211-1212)");
    cv8(abs v("L000000X"), "L000000X", "abs with sign 'L': returned unchanged (A:1211-1212)");
    cv8(abs v("X0000001"), "XXXXXXXX", "abs with sign X: 0 - L, CONV_SIGNED makes all X");
    cv8(abs v("H0000000"), "10000000", "abs sign 'H' is not '0'/'L': 0 - (H=1 -> -128) wraps to -128");
    -- ---- "*" (S:209-216 -> A:427-462 mult(SIGNED,SIGNED): width L'length + R'length)
    cv16(v("11111111") * v("11111111"), "0000000000000001", "mult -1 * -1 = 1 in 16 bits");
    cv16(v("01111111") * v("10000000"), "1100000010000000", "mult 127 * -128 = -16256 = C080 (ABS(-128) wraps, '0' & ABS = +128, A:427-462)");
    cv16(v("10000000") * v("10000000"), "0100000000000000", "mult -128 * -128 = 16384");
    cv16(v("00000011") * v("11111110"), "1111111111111010", "mult 3 * -2 = -6");
    cv7(v("1111") * v("011"), "1111101", "mult 4-bit -1 * 3-bit 3 = -3 in 7 bits");
    cv16(v("00000000") * v("00000101"), "0000000000000000", "mult 0 * 5");
    cv16(v("0000000X") * v("00000001"), "XXXXXXXXXXXXXXXX", "mult with X -> all X (A:427-462), 16 bits");
    -- ---- comparisons vector,vector (S:218-300 -> A:1276-1325 is_less / is_less_or_equal, signs first)
    cb(v("11111111") < v("00000000"), true, "lt -1<0");
    cb(v("10000000") < v("01111111"), true, "lt -128<127");
    cb(v("01111111") < v("10000000"), false, "lt 127<-128");
    cb(v("0101") < v("00000110"), true, "lt 4-bit 5<6 (sign-extended)");
    cb(v("1000") < v("00000000"), true, "lt 4-bit -8<0 (sign-extended)");
    cb(v("00000101") < v("00000101"), false, "lt equal");
    cb(v("00000101") <= v("00000101"), true, "le equal");
    cb(v("11111111") <= v("00000000"), true, "le -1<=0");
    cb(v("00000001") > v("11111111"), true, "gt 1>-1");
    cb(v("10000000") > v("01111111"), false, "gt -128>127");
    cb(v("11111111") >= v("00000000"), false, "ge -1>=0");
    cb(v("11111111") >= v("11111111"), true, "ge equal");
    cb(v("1111") = v("11111111"), true, "eq sign-extended -1 (A:1741-1747 CONV_SIGNED to max length)");
    cb(v("1111") = v("00001111"), false, "eq 4-bit -1 vs 15");
    cb(v("1111") /= v("11111111"), false, "ne sign-extended -1");
    cb(v("0101") /= v("00000100"), true, "ne 5 vs 4");
    -- ---- comparisons vector,integer (length = L'length: A:1437-1444 "<", A:1601-1609 ">"; integer wraps to L'length bits)
    cb(v("11111111") < 0, true, "lt -1<0");
    cb(v("00000000") > (-1), true, "gt 0>-1");
    cb(v("01111111") < 200, false, "lt 127<200: CONV_SIGNED(200,8) = -56, signs differ, A(sign)='0' -> false");
    cb(v("01111111") > 200, true, "gt 127>200: is_less(-56,127): A(sign)='1' -> true");
    cb(v("11111111") <= 255, true, "le -1<=255: 255 wraps to -1, equal -> true");
    cb(v("00000100") >= 260, true, "ge 4>=260: 260 wraps to 4, equal -> true");
    cb(v("11111111") = (-1), true, "eq -1");
    cb(v("11111111") = 255, true, "eq vec=255: CONV_SIGNED(255,8) = -1 (A:1786-1792 length = L'length)");
    cb(v("00000101") = 5, true, "eq 5");
    cb(v("00000101") /= 261, false, "ne vec/=261: 261 wraps to 5");
    cb(v("00000101") /= 6, true, "ne 5/=6");
    -- ---- comparisons integer,vector (length = R'length)
    cb((-1) < v("00000000"), true, "int<vec -1<0");
    cb(5 >= v("00000110"), false, "int>=vec 5>=6");
    cb(300 = v("00101100"), true, "int=vec: 300 wraps to 44");
    cb(3 /= v("00000011"), false, "int/=vec equal");
    cb(200 < v("00000000"), true, "int<vec 200<0: CONV_SIGNED(200,8) = -56 < 0");
    -- ---- comparisons with metavalues (is_less A:1276-1301: differing signs give A(sign)='1', X is not '1')
    cb(v("0000000X") < v("00000001"), false, "lt X vs 1: all-X operand, sign X /= 0, A(sign)='1' false");
    cb(v("0000000X") <= v("00000001"), false, "le X vs 1: signs differ, A(sign)='1' false (A:1303-1325)");
    cb(v("00000001") > v("0000000X"), false, "gt 1 > X: is_less(X, 1): A(sign)=X, not '1' -> false");
    cb(v("00000001") >= v("0000000X"), false, "ge 1 >= X: is_less_or_equal(X, 1) false");
    cb(v("0000000X") < v("0000000U"), false, "lt X vs U: both all X, equal signs, no bit is 0/1 -> false");
    cb(v("0000000X") <= v("0000000U"), false, "le X vs U: result recomputed from 0/1 tests -> false");
    cb(v("0000000X") = v("0000000U"), true, "eq X vs U: both all X, bitwise_eql true (A:1741-1747)");
    cb(v("0000000X") /= v("0000000U"), false, "ne X vs U");
    cb(v("0000000X") = v("00000001"), false, "eq X vs 1");
    cb(v("0000000X") = 1, false, "eq X vs integer 1");
    -- ---- SHL / SHR (S:321-331 -> SHL(SIGNED, UNSIGNED(COUNT)) A:1908-1936; SHR A:1967-1995: sign fill)
    cv8(SHL(v("00000001"), v("011")), "00001000", "shl 1<<3");
    cv8(SHL(v("10000001"), v("1")), "00000010", "shl by 1 drops msb, zero fill");
    cv8(SHL(v("00000011"), v("10")), "00001100", "shl 3<<2 (count 10 = 2, UNSIGNED)");
    cv8(SHL(v("11111111"), v("1000")), "00000000", "shl by 8: 2**3 > result_msb -> zeros");
    cv8(SHL(v("11111111"), v("0000")), "11111111", "shl by 0");
    cv8(SHR(v("10000001"), v("1")), "11000000", "shr by 1: sign fill");
    cv8(SHR(v("01000000"), v("11")), "00001000", "shr 64>>3");
    cv8(SHR(v("10000000"), v("110")), "11111110", "shr -128 >> 6 (count 110 = 6, UNSIGNED)");
    cv8(SHR(v("10000001"), v("1000")), "11111111", "shr by 8: all sign bits");
    cv8(SHR(v("01111111"), v("1000")), "00000000", "shr positive by 8");
    cv8(SHL(v("00000001"), v("00H")), "00000010", "shl count H = 1 (MAKE_BINARY A:233-243)");
    cv8(SHL(v("00000001"), v("00X")), "XXXXXXXX", "shl count X -> all X (A:1908-1920)");
    cv8(SHR(v("00000001"), v("0U1")), "XXXXXXXX", "shr count U -> all X (A:1967-1980)");
    cv8(SHL(v("0000000U"), v("001")), "000000U0", "shl keeps U in arg (ARG not made binary)");
    cv8(SHR(v("U0000000"), v("001")), "UU000000", "shr by 1 keeps U and sign-fills with U (sign_bit := ARG(left), A:1967-1983)");
    -- ---- CONV_INTEGER (S:335-341 -> A:2034-2062: two's complement, metavalue bit = 0 with warning)
    ci(conv_integer(v("11111111")), -1, "conv_integer -1");
    ci(conv_integer(v("10000000")), -128, "conv_integer -128");
    ci(conv_integer(v("01111111")), 127, "conv_integer 127");
    ci(conv_integer(v("00000000")), 0, "conv_integer 0");
    ci(conv_integer(v("1")), -1, "conv_integer 1-bit '1' = -1 (result 0 - 2**0, A:2034-2062)");
    ci(conv_integer(v("0")), 0, "conv_integer 1-bit '0'");
    ci(conv_integer(v("0000000X")), 0, "conv_integer X bit -> 0 + warning (A:2034-2062)");
    ci(conv_integer(v("1000000X")), -128, "conv_integer 1000000X = -128 + 0");
    ci(conv_integer(v("X0000001")), 1, "conv_integer X sign element: MAKE_BINARY X is not '1' -> positive 1");
    ci(conv_integer(v("H0000000")), -128, "conv_integer sign H is '1' (A:2034-2062)");
    ci(conv_integer(v("L0000001")), 1, "conv_integer sign L is '0'");
    ci(conv_integer(v("11111111111111111111111111111111")), -1, "conv_integer 32 ones: (result - 2**30) - 2**30 (A:2034-2062)");
    ci(conv_integer(v("10000000000000000000000000000000")), -2147483648, "conv_integer 32-bit min");
    ci(conv_integer(v("01111111111111111111111111111111")), 2147483647, "conv_integer 32-bit max");

    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
