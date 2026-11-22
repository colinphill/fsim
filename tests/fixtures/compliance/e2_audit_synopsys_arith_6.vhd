-- fsim: top=e2_audit_synopsys_arith_6(t) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys STD_LOGIC_ARITH unary "+", "-" and "ABS" (third_party/synopsys-ieee/std_logic_arith.vhdl :1187-1255):
-- unary + returns its operand unchanged, metavalues included (:1187-1199,:1220-1232); "-" is 0 - L (:1201,:1234); ABS returns L unchanged when L(left) is '0' or 'L' (raw, other elements included) else 0 - L (:1209,:1244).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_6 is end entity;

architecture t of e2_audit_synopsys_arith_6 is
  constant cS_0 : signed(0 downto 0) := "0";
  constant cS_0000 : signed(3 downto 0) := "0000";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0101 : signed(3 downto 0) := "0101";
  constant cS_0Z10 : signed(3 downto 0) := "0Z10";
  constant cS_1 : signed(0 downto 0) := "1";
  constant cS_1000 : signed(3 downto 0) := "1000";
  constant cS_1011 : signed(3 downto 0) := "1011";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_H : signed(0 downto 0) := "H";
  constant cS_H011 : signed(3 downto 0) := "H011";
  constant cS_L : signed(0 downto 0) := "L";
  constant cS_L1X0 : signed(3 downto 0) := "L1X0";
  constant cS_U000 : signed(3 downto 0) := "U000";
  constant cS_X011 : signed(3 downto 0) := "X011";
  constant cU_0110 : unsigned(3 downto 0) := "0110";
  constant cU_01X0 : unsigned(3 downto 0) := "01X0";
  constant cU_1111 : unsigned(3 downto 0) := "1111";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant cU_Z : unsigned(0 downto 0) := "Z";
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
    variable r_u1 : unsigned(0 downto 0);
    variable r_u4 : unsigned(3 downto 0);
    variable r_v1 : std_logic_vector(0 downto 0);
    variable r_v4 : std_logic_vector(3 downto 0);
  begin
    r_s4 := - cS_0011; chk(std_logic_vector(r_s4), "1101", "- S 0011");  -- :1201 0 - L: CONV_SIGNED(L,4)=0011 -> 1101
    r_v4 := - cS_0011; chk(r_v4, "1101", "- S>V 0011");  -- :1234 tmp := 0 - L -> 1101
    r_s4 := abs cS_0011; chk(std_logic_vector(r_s4), "0011", "abs S 0011");  -- :1209 sign element 0 is 0/L: returned unchanged
    r_v4 := abs cS_0011; chk(r_v4, "0011", "abs S>V 0011");  -- :1244 sign element 0 is 0/L: returned unchanged
    r_s4 := + cS_0011; chk(std_logic_vector(r_s4), "0011", "+ S 0011");  -- :1194 unchanged
    r_v4 := + cS_0011; chk(r_v4, "0011", "+ S>V 0011");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_1000; chk(std_logic_vector(r_s4), "1000", "- S 1000");  -- :1201 0 - L: CONV_SIGNED(L,4)=1000 -> 1000
    r_v4 := - cS_1000; chk(r_v4, "1000", "- S>V 1000");  -- :1234 tmp := 0 - L -> 1000
    r_s4 := abs cS_1000; chk(std_logic_vector(r_s4), "1000", "abs S 1000");  -- :1209 0 - L = 1000
    r_v4 := abs cS_1000; chk(r_v4, "1000", "abs S>V 1000");  -- :1244 0 - L = 1000
    r_s4 := + cS_1000; chk(std_logic_vector(r_s4), "1000", "+ S 1000");  -- :1194 unchanged
    r_v4 := + cS_1000; chk(r_v4, "1000", "+ S>V 1000");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_0000; chk(std_logic_vector(r_s4), "0000", "- S 0000");  -- :1201 0 - L: CONV_SIGNED(L,4)=0000 -> 0000
    r_v4 := - cS_0000; chk(r_v4, "0000", "- S>V 0000");  -- :1234 tmp := 0 - L -> 0000
    r_s4 := abs cS_0000; chk(std_logic_vector(r_s4), "0000", "abs S 0000");  -- :1209 sign element 0 is 0/L: returned unchanged
    r_v4 := abs cS_0000; chk(r_v4, "0000", "abs S>V 0000");  -- :1244 sign element 0 is 0/L: returned unchanged
    r_s4 := + cS_0000; chk(std_logic_vector(r_s4), "0000", "+ S 0000");  -- :1194 unchanged
    r_v4 := + cS_0000; chk(r_v4, "0000", "+ S>V 0000");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_1111; chk(std_logic_vector(r_s4), "0001", "- S 1111");  -- :1201 0 - L: CONV_SIGNED(L,4)=1111 -> 0001
    r_v4 := - cS_1111; chk(r_v4, "0001", "- S>V 1111");  -- :1234 tmp := 0 - L -> 0001
    r_s4 := abs cS_1111; chk(std_logic_vector(r_s4), "0001", "abs S 1111");  -- :1209 0 - L = 0001
    r_v4 := abs cS_1111; chk(r_v4, "0001", "abs S>V 1111");  -- :1244 0 - L = 0001
    r_s4 := + cS_1111; chk(std_logic_vector(r_s4), "1111", "+ S 1111");  -- :1194 unchanged
    r_v4 := + cS_1111; chk(r_v4, "1111", "+ S>V 1111");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_0101; chk(std_logic_vector(r_s4), "1011", "- S 0101");  -- :1201 0 - L: CONV_SIGNED(L,4)=0101 -> 1011
    r_v4 := - cS_0101; chk(r_v4, "1011", "- S>V 0101");  -- :1234 tmp := 0 - L -> 1011
    r_s4 := abs cS_0101; chk(std_logic_vector(r_s4), "0101", "abs S 0101");  -- :1209 sign element 0 is 0/L: returned unchanged
    r_v4 := abs cS_0101; chk(r_v4, "0101", "abs S>V 0101");  -- :1244 sign element 0 is 0/L: returned unchanged
    r_s4 := + cS_0101; chk(std_logic_vector(r_s4), "0101", "+ S 0101");  -- :1194 unchanged
    r_v4 := + cS_0101; chk(r_v4, "0101", "+ S>V 0101");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_1011; chk(std_logic_vector(r_s4), "0101", "- S 1011");  -- :1201 0 - L: CONV_SIGNED(L,4)=1011 -> 0101
    r_v4 := - cS_1011; chk(r_v4, "0101", "- S>V 1011");  -- :1234 tmp := 0 - L -> 0101
    r_s4 := abs cS_1011; chk(std_logic_vector(r_s4), "0101", "abs S 1011");  -- :1209 0 - L = 0101
    r_v4 := abs cS_1011; chk(r_v4, "0101", "abs S>V 1011");  -- :1244 0 - L = 0101
    r_s4 := + cS_1011; chk(std_logic_vector(r_s4), "1011", "+ S 1011");  -- :1194 unchanged
    r_v4 := + cS_1011; chk(r_v4, "1011", "+ S>V 1011");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_H011; chk(std_logic_vector(r_s4), "0101", "- S H011");  -- :1201 0 - L: CONV_SIGNED(L,4)=1011 -> 0101
    r_v4 := - cS_H011; chk(r_v4, "0101", "- S>V H011");  -- :1234 tmp := 0 - L -> 0101
    r_s4 := abs cS_H011; chk(std_logic_vector(r_s4), "0101", "abs S H011");  -- :1209 0 - L = 0101
    r_v4 := abs cS_H011; chk(r_v4, "0101", "abs S>V H011");  -- :1244 0 - L = 0101
    r_s4 := + cS_H011; chk(std_logic_vector(r_s4), "H011", "+ S H011");  -- :1194 unchanged
    r_v4 := + cS_H011; chk(r_v4, "H011", "+ S>V H011");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_L1X0; chk(std_logic_vector(r_s4), "XXXX", "- S L1X0");  -- :1201 0 - L: CONV_SIGNED(L,4)=XXXX -> XXXX
    r_v4 := - cS_L1X0; chk(r_v4, "XXXX", "- S>V L1X0");  -- :1234 tmp := 0 - L -> XXXX
    r_s4 := abs cS_L1X0; chk(std_logic_vector(r_s4), "L1X0", "abs S L1X0");  -- :1209 sign element L is 0/L: returned unchanged
    r_v4 := abs cS_L1X0; chk(r_v4, "L1X0", "abs S>V L1X0");  -- :1244 sign element L is 0/L: returned unchanged
    r_s4 := + cS_L1X0; chk(std_logic_vector(r_s4), "L1X0", "+ S L1X0");  -- :1194 unchanged
    r_v4 := + cS_L1X0; chk(r_v4, "L1X0", "+ S>V L1X0");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_X011; chk(std_logic_vector(r_s4), "XXXX", "- S X011");  -- :1201 0 - L: CONV_SIGNED(L,4)=XXXX -> XXXX
    r_v4 := - cS_X011; chk(r_v4, "XXXX", "- S>V X011");  -- :1234 tmp := 0 - L -> XXXX
    r_s4 := abs cS_X011; chk(std_logic_vector(r_s4), "XXXX", "abs S X011");  -- :1209 0 - L = XXXX
    r_v4 := abs cS_X011; chk(r_v4, "XXXX", "abs S>V X011");  -- :1244 0 - L = XXXX
    r_s4 := + cS_X011; chk(std_logic_vector(r_s4), "X011", "+ S X011");  -- :1194 unchanged
    r_v4 := + cS_X011; chk(r_v4, "X011", "+ S>V X011");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_0Z10; chk(std_logic_vector(r_s4), "XXXX", "- S 0Z10");  -- :1201 0 - L: CONV_SIGNED(L,4)=XXXX -> XXXX
    r_v4 := - cS_0Z10; chk(r_v4, "XXXX", "- S>V 0Z10");  -- :1234 tmp := 0 - L -> XXXX
    r_s4 := abs cS_0Z10; chk(std_logic_vector(r_s4), "0Z10", "abs S 0Z10");  -- :1209 sign element 0 is 0/L: returned unchanged
    r_v4 := abs cS_0Z10; chk(r_v4, "0Z10", "abs S>V 0Z10");  -- :1244 sign element 0 is 0/L: returned unchanged
    r_s4 := + cS_0Z10; chk(std_logic_vector(r_s4), "0Z10", "+ S 0Z10");  -- :1194 unchanged
    r_v4 := + cS_0Z10; chk(r_v4, "0Z10", "+ S>V 0Z10");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s1 := - cS_1; chk(std_logic_vector(r_s1), "1", "- S 1");  -- :1201 0 - L: CONV_SIGNED(L,1)=1 -> 1
    r_v1 := - cS_1; chk(r_v1, "1", "- S>V 1");  -- :1234 tmp := 0 - L -> 1
    r_s1 := abs cS_1; chk(std_logic_vector(r_s1), "1", "abs S 1");  -- :1209 0 - L = 1
    r_v1 := abs cS_1; chk(r_v1, "1", "abs S>V 1");  -- :1244 0 - L = 1
    r_s1 := + cS_1; chk(std_logic_vector(r_s1), "1", "+ S 1");  -- :1194 unchanged
    r_v1 := + cS_1; chk(r_v1, "1", "+ S>V 1");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s1 := - cS_0; chk(std_logic_vector(r_s1), "0", "- S 0");  -- :1201 0 - L: CONV_SIGNED(L,1)=0 -> 0
    r_v1 := - cS_0; chk(r_v1, "0", "- S>V 0");  -- :1234 tmp := 0 - L -> 0
    r_s1 := abs cS_0; chk(std_logic_vector(r_s1), "0", "abs S 0");  -- :1209 sign element 0 is 0/L: returned unchanged
    r_v1 := abs cS_0; chk(r_v1, "0", "abs S>V 0");  -- :1244 sign element 0 is 0/L: returned unchanged
    r_s1 := + cS_0; chk(std_logic_vector(r_s1), "0", "+ S 0");  -- :1194 unchanged
    r_v1 := + cS_0; chk(r_v1, "0", "+ S>V 0");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s1 := - cS_L; chk(std_logic_vector(r_s1), "0", "- S L");  -- :1201 0 - L: CONV_SIGNED(L,1)=0 -> 0
    r_v1 := - cS_L; chk(r_v1, "0", "- S>V L");  -- :1234 tmp := 0 - L -> 0
    r_s1 := abs cS_L; chk(std_logic_vector(r_s1), "L", "abs S L");  -- :1209 sign element L is 0/L: returned unchanged
    r_v1 := abs cS_L; chk(r_v1, "L", "abs S>V L");  -- :1244 sign element L is 0/L: returned unchanged
    r_s1 := + cS_L; chk(std_logic_vector(r_s1), "L", "+ S L");  -- :1194 unchanged
    r_v1 := + cS_L; chk(r_v1, "L", "+ S>V L");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s1 := - cS_H; chk(std_logic_vector(r_s1), "1", "- S H");  -- :1201 0 - L: CONV_SIGNED(L,1)=1 -> 1
    r_v1 := - cS_H; chk(r_v1, "1", "- S>V H");  -- :1234 tmp := 0 - L -> 1
    r_s1 := abs cS_H; chk(std_logic_vector(r_s1), "1", "abs S H");  -- :1209 0 - L = 1
    r_v1 := abs cS_H; chk(r_v1, "1", "abs S>V H");  -- :1244 0 - L = 1
    r_s1 := + cS_H; chk(std_logic_vector(r_s1), "H", "+ S H");  -- :1194 unchanged
    r_v1 := + cS_H; chk(r_v1, "H", "+ S>V H");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_U000; chk(std_logic_vector(r_s4), "XXXX", "- S U000");  -- :1201 0 - L: CONV_SIGNED(L,4)=XXXX -> XXXX
    r_v4 := - cS_U000; chk(r_v4, "XXXX", "- S>V U000");  -- :1234 tmp := 0 - L -> XXXX
    r_s4 := abs cS_U000; chk(std_logic_vector(r_s4), "XXXX", "abs S U000");  -- :1209 0 - L = XXXX
    r_v4 := abs cS_U000; chk(r_v4, "XXXX", "abs S>V U000");  -- :1244 0 - L = XXXX
    r_s4 := + cS_U000; chk(std_logic_vector(r_s4), "U000", "+ S U000");  -- :1194 unchanged
    r_v4 := + cS_U000; chk(r_v4, "U000", "+ S>V U000");  -- :1227 STD_LOGIC_VECTOR(L)
    r_u4 := + cU_0110; chk(std_logic_vector(r_u4), "0110", "+ U 0110");  -- :1187 unchanged
    r_v4 := + cU_0110; chk(r_v4, "0110", "+ U>V 0110");  -- :1220 STD_LOGIC_VECTOR(L)
    r_u4 := + cU_1111; chk(std_logic_vector(r_u4), "1111", "+ U 1111");  -- :1187 unchanged
    r_v4 := + cU_1111; chk(r_v4, "1111", "+ U>V 1111");  -- :1220 STD_LOGIC_VECTOR(L)
    r_u4 := + cU_H0L1; chk(std_logic_vector(r_u4), "H0L1", "+ U H0L1");  -- :1187 unchanged
    r_v4 := + cU_H0L1; chk(r_v4, "H0L1", "+ U>V H0L1");  -- :1220 STD_LOGIC_VECTOR(L)
    r_u4 := + cU_01X0; chk(std_logic_vector(r_u4), "01X0", "+ U 01X0");  -- :1187 unchanged
    r_v4 := + cU_01X0; chk(r_v4, "01X0", "+ U>V 01X0");  -- :1220 STD_LOGIC_VECTOR(L)
    r_u1 := + cU_Z; chk(std_logic_vector(r_u1), "Z", "+ U Z");  -- :1187 unchanged
    r_v1 := + cU_Z; chk(r_v1, "Z", "+ U>V Z");  -- :1220 STD_LOGIC_VECTOR(L)
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
