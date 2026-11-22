-- fsim: top=e2_audit_synopsys_misc_1(test) std=1993
-- SPDX-License-Identifier: Apache-2.0
--
-- BD2 E2 D-a2 audit: Synopsys STD_LOGIC_UNSIGNED (vendored
-- third_party/synopsys-ieee/std_logic_unsigned.vhdl, wrappers over the
-- std_logic_arith bodies in std_logic_arith.vhdl).  Audited: + - * unary +,
-- < <= > >= = /= (vector/vector, vector/integer, integer/vector), SHL, SHR,
-- CONV_INTEGER.  Every expected value is derived from the body text; the
-- citations are  U:<line>  = std_logic_unsigned.vhdl  and  A:<line> =
-- std_logic_arith.vhdl.  Metavalue rule (A:259-285, A:2118-2140): any of
-- U X Z W - anywhere in an arithmetic operand makes the converted operand all
-- 'X'; L and H count as 0 and 1 (tbl_BINARY A:216-217).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;
use ieee.std_logic_unsigned.all;

entity e2_audit_synopsys_misc_1 is
end entity;

architecture test of e2_audit_synopsys_misc_1 is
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
      report "unsigned: " & nm & " got " & r & " expected " & exp severity error;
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
      report "unsigned: " & nm & " got " & r & " expected " & exp severity error;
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
      report "unsigned: " & nm & " got " & r & " expected " & exp severity error;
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
      report "unsigned: " & nm & " got " & r & " expected " & exp severity error;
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
      report "unsigned: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cb(got : boolean; exp : boolean; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "unsigned: " & nm & " got " & boolean'image(got) & " expected " & boolean'image(exp) severity error;
    end if;
  end procedure;
  procedure ci(got : integer; exp : integer; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "unsigned: " & nm & " got " & integer'image(got) & " expected " & integer'image(exp) severity error;
    end if;
  end procedure;
begin
  process
    variable a, b : std_logic_vector(7 downto 0);
    variable w : std_logic_vector(30 downto 0);
  begin
    -- ---- "+" vector,vector (U:100-107; A:794-803 unsigned_plus after zero extension A:2118)
    cv8(v("11001000") + v("01100100"), "00101100", "add 200+100 wraps to 44");
    cv8(v("11111111") + v("0001"), "00000000", "add 255+1 (4-bit rhs, length=max=8, U:101) wraps");
    cv8(v("0001") + v("11111111"), "00000000", "add 1+255 (4-bit lhs)");
    cv4(v("0011") + v("0101"), "1000", "add 4-bit 3+5=8, result length 4");
    cv8(v("00000011") + v("1111"), "00010010", "add 3+15=18 mixed length");
    -- ---- "+" vector,integer (U:109-115; A:838-847: 9-bit signed add, low 8 bits A:2139-2158)
    cv8(v("11111111") + 1, "00000000", "add vec+1 255+1");
    cv8(v("00010000") + (-1), "00001111", "add vec+(-1) 16-1=15");
    cv8(v("00000000") + (-1), "11111111", "add 0+(-1) = 9-bit all ones, low 8");
    cv8(v("11111111") + 256, "11111111", "add vec+256 low 8 bits 255+256=511 -> FF");
    -- ---- "+" integer,vector (U:117-123; A:849-858)
    cv8(5 + v("11111110"), "00000011", "add 5+254 = 259 -> 03");
    -- ---- "+" vector,std_logic (U:125-131; A:882-891 unsigned_plus with CONV_UNSIGNED(sul) A:2160-2171)
    -- ---- "-" (U:141-179; A:927 unsigned_minus; A:1097/1108/1141/1152 9-bit signed minus)
    cv8(v("00000101") - v("00000111"), "11111110", "sub 5-7 wraps to FE");
    cv8(v("0101") - v("00000111"), "11111110", "sub 4-bit lhs 5-7 (length 8)");
    cv8(v("00000000") - 1, "11111111", "sub 0-1");
    cv8(v("00000101") - 3, "00000010", "sub 5-3");
    cv8(3 - v("00000101"), "11111110", "sub 3-5 = 9-bit 1_1111_1110 -> FE");
    cv8(v("00000101") - v("0000000X"), "XXXXXXXX", "sub with X -> all X (A:546-556)");
    -- ---- unary + (U:181-186; A:1220-1225 identity)
    cv8(+v("10100101"), "10100101", "unary plus");
    -- ---- "*" (U:188-194; A:643-650 -> mult A:461-485; width L'length+R'length)
    cv16(v("00001111") * v("00010001"), "0000000011111111", "mult 15*17=255 in 16 bits");
    cv16(v("11111111") * v("11111111"), "1111111000000001", "mult 255*255=65025=FE01");
    cv7(v("1010") * v("110"), "0111100", "mult 10*6=60 in 4+3=7 bits");
    cv16(v("00000000") * v("00000101"), "0000000000000000", "mult 0*5");
    cv16(v("0000000X") * v("00000010"), "XXXXXXXXXXXXXXXX", "mult with X -> all X (A:466-469), 16 bits");
    -- ---- metavalues through + (A:259-285 MAKE_BINARY; A:574-583)
    cv8(v("0000000X") + v("00000001"), "XXXXXXXX", "add X lsb -> all X");
    cv8(v("0000000U") + v("00000001"), "XXXXXXXX", "add U -> all X (not U)");
    cv8(v("0000000Z") + v("00000001"), "XXXXXXXX", "add Z -> all X");
    cv8(v("0000000W") + v("00000001"), "XXXXXXXX", "add W -> all X");
    cv8(v("0000000-") + v("00000001"), "XXXXXXXX", "add - -> all X");
    cv8(v("00000001") + v("0000000X"), "XXXXXXXX", "add rhs X -> all X");
    cv8(v("0000000H") + v("00000001"), "00000010", "add H (=1) + 1");
    cv8(v("0000000L") + v("00000001"), "00000001", "add L (=0) + 1");
    cv8(v("000000HL") + v("00000001"), "00000011", "add 'HL'=2 + 1");
    -- ---- comparisons vector,vector (U:197-297; A:1331-1375 unsigned_is_less/_or_equal, A:1732 bitwise_eql)
    cb(v("10000000") < v("01111111"), false, "lt 128<127");
    cb(v("01111111") < v("10000000"), true, "lt 127<128");
    cb(v("1111") < v("00010000"), true, "lt 15<16 mixed length");
    cb(v("00010000") < v("1111"), false, "lt 16<15 mixed length");
    cb(v("00000101") < v("00000101"), false, "lt equal");
    cb(v("00000101") <= v("00000101"), true, "le equal");
    cb(v("00000110") <= v("00000101"), false, "le 6<=5");
    cb(v("10000000") > v("01111111"), true, "gt 128>127");
    cb(v("00000101") > v("00000101"), false, "gt equal");
    cb(v("00000101") >= v("00000101"), true, "ge equal");
    cb(v("0000") >= v("00000001"), false, "ge 0>=1");
    cb(v("0101") = v("00000101"), true, "eq mixed length (zero extended)");
    cb(v("0101") = v("00000100"), false, "eq different");
    cb(v("0101") /= v("00000101"), false, "ne equal");
    cb(v("0101") /= v("00000100"), true, "ne different");
    -- ---- comparisons vector,integer (A:1417 <, A:1499 <=, A:1581 >, A:1663 >=: 9-bit signed
    --      compare, integer truncated to 9 bits by CONV_SIGNED A:2178-2203)
    cb(v("11111111") < 255, false, "lt vec<255");
    cb(v("11111110") < 255, true, "lt vec 254<255");
    cb(v("11111111") < 256, false, "lt vec<256: 256 truncates to 9-bit -256 (A:2178-2196), is_less A:1276-1283 sign differs -> A(sign)='1' = false");
    cb(v("11111111") > 256, true, "gt vec>256: is_less(-256, 255) -> sign differs, A(sign)='1' -> true (A:1581-1589)");
    cb(v("11111111") < (-1), false, "lt vec<-1: 255 vs -1, sign differs, A(sign)='0' -> false");
    cb(v("00000000") > (-1), true, "gt 0>-1");
    cb(v("11111111") <= 255, true, "le vec<=255");
    cb(v("11111111") >= 255, true, "ge vec>=255");
    cb(v("11111110") >= 255, false, "ge 254>=255");
    cb(v("00000101") = 5, true, "eq vec=5 (U:275; A:1768)");
    cb(v("00000101") = (-5), false, "eq vec=-5");
    cb(v("11111111") = 255, true, "eq vec=255");
    cb(v("00000101") /= 5, false, "ne vec/=5");
    cb(v("00000101") /= 6, true, "ne vec/=6");
    cb(v("0000000X") = 5, false, "eq X vec = 5 (bitwise_eql X /= bit A:1706-1716)");
    cb(v("0000000X") /= 5, true, "ne X vec /= 5 (A:1719-1729)");
    -- ---- comparisons integer,vector (U:210,228,246,264,280,295; A:1427,1509,1591,1673,1777,1851)
    cb((-1) < v("00000000"), true, "int<vec -1<0");
    cb(5 <= v("00000101"), true, "int<=vec 5<=5");
    cb(6 <= v("00000101"), false, "int<=vec 6<=5");
    cb(255 > v("11111110"), true, "int>vec 255>254");
    cb(5 >= v("00000110"), false, "int>=vec 5>=6");
    cb(255 = v("11111111"), true, "int=vec 255");
    cb(255 /= v("11111110"), true, "int/=vec");
    -- ---- comparisons with metavalues (all-X operand: a_is_0 false everywhere)
    cb(v("0000000X") < v("11111111"), false, "lt X vs FF: result starts FALSE, never set (A:1331-1349)");
    cb(v("0000000X") <= v("11111111"), true, "le X vs FF: b_is_1 and result keeps TRUE (A:1354-1373)");
    cb(v("0000000X") <= v("00000000"), false, "le X vs 0: b_is_1 false, a_is_0 false -> FALSE");
    cb(v("0000000X") >= v("00000000"), true, "ge X vs 0: is_less_or_equal(0, X): a_is_0 and result -> TRUE");
    cb(v("0000000X") > v("00000000"), false, "gt X vs 0: is_less(0, X) stays FALSE");
    cb(v("0000000X") = v("0000000U"), true, "eq X vs U: both convert to all X, bitwise_eql TRUE (A:1706)");
    cb(v("0000000X") = v("00000001"), false, "eq X vs 1");
    cb(v("0000000X") /= v("0000000U"), false, "ne X vs U");
    cb(v("0000000X") /= v("00000001"), true, "ne X vs 1");
    -- ---- SHL / SHR (U:306-314 -> A:1879-1905 / A:1938-1964)
    cv8(SHL(v("00000001"), v("011")), "00001000", "shl 1<<3");
    cv8(SHL(v("10000001"), v("1")), "00000010", "shl 81<<1 drops msb");
    cv8(SHR(v("10000001"), v("1")), "01000000", "shr 81>>1 zero fill (unsigned)");
    cv8(SHL(v("11111111"), v("1000")), "00000000", "shl by 8: 2**3 > result_msb -> zeros");
    cv8(SHR(v("11111111"), v("1000")), "00000000", "shr by 8");
    cv8(SHL(v("11111111"), v("0000")), "11111111", "shl by 0");
    cv8(SHL(v("00000001"), v("00H")), "00000010", "shl count H = 1 (MAKE_BINARY)");
    cv8(SHL(v("00000001"), v("00X")), "XXXXXXXX", "shl count X -> all X (A:1888-1892)");
    cv8(SHR(v("00000001"), v("0U1")), "XXXXXXXX", "shr count U -> all X (A:1947-1951)");
    cv8(SHL(v("0000000U"), v("001")), "000000U0", "shl keeps U in arg (no MAKE_BINARY on ARG, A:1893)");
    cv8(SHR(v("U0000000"), v("001")), "0U000000", "shr keeps U in arg");
    cv8(SHL(v("00000011"), v("10")), "00001100", "shl 3<<2");
    cv8(SHR(v("11000000"), v("110")), "00000011", "shr C0>>6");
    -- ---- CONV_INTEGER (U:300-304 -> A:2007-2032: unsigned, metavalue bit counts 0 with warning)
    ci(conv_integer(v("11111111")), 255, "conv_integer FF");
    ci(conv_integer(v("00000000")), 0, "conv_integer 0");
    ci(conv_integer(v("1")), 1, "conv_integer 1-bit");
    ci(conv_integer(v("0000000H")), 1, "conv_integer H=1");
    ci(conv_integer(v("0000000X")), 0, "conv_integer X bit -> 0 + warning (A:2022-2027)");
    ci(conv_integer(v("1000000X")), 128, "conv_integer 1000000X = 128 (X bit 0)");
    ci(conv_integer(v("1U0Z0W0-")), 128, "conv_integer only the leading 1");
    w := (others => '1');
    ci(conv_integer(w), 2147483647, "conv_integer 31 ones (A:2013 length<=31)");
    -- ---- result ranges are (length-1 downto 0) (U:101-102)
    a := v("00000011");
    b := a + a;
    cv8(b, "00000110", "add variables");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
