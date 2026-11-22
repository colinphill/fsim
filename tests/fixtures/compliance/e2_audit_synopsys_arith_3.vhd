-- fsim: top=e2_audit_synopsys_arith_3(t) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys STD_LOGIC_ARITH "+" and "-" with one UNSIGNED and one SIGNED operand (third_party/synopsys-ieee/std_logic_arith.vhdl, body :691-708,:816-838,:947-966,:1075-1096):
-- the UNSIGNED operand converts with CONV_SIGNED (zero extension, :2205) to max(Ll+1,Rl) / max(Ll,Rl+1) elements, then plus/minus (:489-541); result SIGNED or STD_LOGIC_VECTOR.
-- CHANGED RESULT expected: the projected package rejects these operators (FSIM-ELAB-067).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_3 is end entity;

architecture t of e2_audit_synopsys_arith_3 is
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
    variable r_s4 : signed(3 downto 0);
    variable r_s5 : signed(4 downto 0);
    variable r_s6 : signed(5 downto 0);
    variable r_v4 : std_logic_vector(3 downto 0);
    variable r_v5 : std_logic_vector(4 downto 0);
    variable r_v6 : std_logic_vector(5 downto 0);
  begin
    r_s5 := cU_0011_a + cS_0011; chk(std_logic_vector(r_s5), "00110", "+ US aligned0");  -- :691 len=5 conv 00011,00011 -> 00110
    r_s5 := cU_1111 + cS_1111; chk(std_logic_vector(r_s5), "01110", "+ US aligned1");  -- :691 len=5 conv 01111,11111 -> 01110
    r_s4 := cU_101 + cS_110; chk(std_logic_vector(r_s4), "0011", "+ US aligned2");  -- :691 len=4 conv 0101,1110 -> 0011
    r_s5 := cU_0011 + cS_1111; chk(std_logic_vector(r_s5), "00010", "+ US shift0");  -- :691 len=5 conv 00011,11111 -> 00010
    r_s5 := cU_1111 + cS_110_a; chk(std_logic_vector(r_s5), "01101", "+ US shift1");  -- :691 len=5 conv 01111,11110 -> 01101
    r_s5 := cU_101_a + cS_00011; chk(std_logic_vector(r_s5), "01000", "+ US shift2");  -- :691 len=5 conv 00101,00011 -> 01000
    r_s5 := cU_H0L1 + cS_0011; chk(std_logic_vector(r_s5), "01100", "+ US H/L");  -- :691 len=5 conv 01001,00011 -> 01100
    r_s5 := cU_01X0 + cS_1111; chk(std_logic_vector(r_s5), "XXXXX", "+ US meta-left");  -- :691 len=5 conv XXXXX,11111 -> XXXXX
    r_s5 := cU_1111 + cS_0Z10; chk(std_logic_vector(r_s5), "XXXXX", "+ US meta-right");  -- :691 len=5 conv 01111,XXXXX -> XXXXX
    r_v5 := cU_0011_a + cS_0011; chk(r_v5, "00110", "+ US>V aligned0");  -- :816 len=5 conv 00011,00011 -> 00110
    r_v5 := cU_1111 + cS_1111; chk(r_v5, "01110", "+ US>V aligned1");  -- :816 len=5 conv 01111,11111 -> 01110
    r_v4 := cU_101 + cS_110; chk(r_v4, "0011", "+ US>V aligned2");  -- :816 len=4 conv 0101,1110 -> 0011
    r_v5 := cU_0011 + cS_1111; chk(r_v5, "00010", "+ US>V shift0");  -- :816 len=5 conv 00011,11111 -> 00010
    r_v5 := cU_1111 + cS_110_a; chk(r_v5, "01101", "+ US>V shift1");  -- :816 len=5 conv 01111,11110 -> 01101
    r_v5 := cU_101_a + cS_00011; chk(r_v5, "01000", "+ US>V shift2");  -- :816 len=5 conv 00101,00011 -> 01000
    r_v5 := cU_H0L1 + cS_0011; chk(r_v5, "01100", "+ US>V H/L");  -- :816 len=5 conv 01001,00011 -> 01100
    r_v5 := cU_01X0 + cS_1111; chk(r_v5, "XXXXX", "+ US>V meta-left");  -- :816 len=5 conv XXXXX,11111 -> XXXXX
    r_v5 := cU_1111 + cS_0Z10; chk(r_v5, "XXXXX", "+ US>V meta-right");  -- :816 len=5 conv 01111,XXXXX -> XXXXX
    r_s5 := cS_0011_a + cU_0011; chk(std_logic_vector(r_s5), "00110", "+ SU aligned0");  -- :701 len=5 conv 00011,00011 -> 00110
    r_s5 := cS_1111 + cU_1111; chk(std_logic_vector(r_s5), "01110", "+ SU aligned1");  -- :701 len=5 conv 11111,01111 -> 01110
    r_s4 := cS_110 + cU_101; chk(std_logic_vector(r_s4), "0011", "+ SU aligned2");  -- :701 len=4 conv 1110,0101 -> 0011
    r_s5 := cS_0011 + cU_1111; chk(std_logic_vector(r_s5), "10010", "+ SU shift0");  -- :701 len=5 conv 00011,01111 -> 10010
    r_s4 := cS_1111 + cU_101_a; chk(std_logic_vector(r_s4), "0100", "+ SU shift1");  -- :701 len=4 conv 1111,0101 -> 0100
    r_s6 := cS_110_a + cU_01111; chk(std_logic_vector(r_s6), "001101", "+ SU shift2");  -- :701 len=6 conv 111110,001111 -> 001101
    r_s5 := cS_H0L1 + cU_0011; chk(std_logic_vector(r_s5), "11100", "+ SU H/L");  -- :701 len=5 conv 11001,00011 -> 11100
    r_s5 := cS_0Z10 + cU_1111; chk(std_logic_vector(r_s5), "XXXXX", "+ SU meta-left");  -- :701 len=5 conv XXXXX,01111 -> XXXXX
    r_s5 := cS_1111 + cU_01X0; chk(std_logic_vector(r_s5), "XXXXX", "+ SU meta-right");  -- :701 len=5 conv 11111,XXXXX -> XXXXX
    r_v5 := cS_0011_a + cU_0011; chk(r_v5, "00110", "+ SU>V aligned0");  -- :827 len=5 conv 00011,00011 -> 00110
    r_v5 := cS_1111 + cU_1111; chk(r_v5, "01110", "+ SU>V aligned1");  -- :827 len=5 conv 11111,01111 -> 01110
    r_v4 := cS_110 + cU_101; chk(r_v4, "0011", "+ SU>V aligned2");  -- :827 len=4 conv 1110,0101 -> 0011
    r_v5 := cS_0011 + cU_1111; chk(r_v5, "10010", "+ SU>V shift0");  -- :827 len=5 conv 00011,01111 -> 10010
    r_v4 := cS_1111 + cU_101_a; chk(r_v4, "0100", "+ SU>V shift1");  -- :827 len=4 conv 1111,0101 -> 0100
    r_v6 := cS_110_a + cU_01111; chk(r_v6, "001101", "+ SU>V shift2");  -- :827 len=6 conv 111110,001111 -> 001101
    r_v5 := cS_H0L1 + cU_0011; chk(r_v5, "11100", "+ SU>V H/L");  -- :827 len=5 conv 11001,00011 -> 11100
    r_v5 := cS_0Z10 + cU_1111; chk(r_v5, "XXXXX", "+ SU>V meta-left");  -- :827 len=5 conv XXXXX,01111 -> XXXXX
    r_v5 := cS_1111 + cU_01X0; chk(r_v5, "XXXXX", "+ SU>V meta-right");  -- :827 len=5 conv 11111,XXXXX -> XXXXX
    r_s5 := cU_0011_a - cS_0011; chk(std_logic_vector(r_s5), "00000", "- US aligned0");  -- :947 len=5 conv 00011,00011 -> 00000
    r_s5 := cU_1111 - cS_1111; chk(std_logic_vector(r_s5), "10000", "- US aligned1");  -- :947 len=5 conv 01111,11111 -> 10000
    r_s4 := cU_101 - cS_110; chk(std_logic_vector(r_s4), "0111", "- US aligned2");  -- :947 len=4 conv 0101,1110 -> 0111
    r_s5 := cU_0011 - cS_1111; chk(std_logic_vector(r_s5), "00100", "- US shift0");  -- :947 len=5 conv 00011,11111 -> 00100
    r_s5 := cU_1111 - cS_110_a; chk(std_logic_vector(r_s5), "10001", "- US shift1");  -- :947 len=5 conv 01111,11110 -> 10001
    r_s5 := cU_101_a - cS_00011; chk(std_logic_vector(r_s5), "00010", "- US shift2");  -- :947 len=5 conv 00101,00011 -> 00010
    r_s5 := cU_H0L1 - cS_0011; chk(std_logic_vector(r_s5), "00110", "- US H/L");  -- :947 len=5 conv 01001,00011 -> 00110
    r_s5 := cU_01X0 - cS_1111; chk(std_logic_vector(r_s5), "XXXXX", "- US meta-left");  -- :947 len=5 conv XXXXX,11111 -> XXXXX
    r_s5 := cU_1111 - cS_0Z10; chk(std_logic_vector(r_s5), "XXXXX", "- US meta-right");  -- :947 len=5 conv 01111,XXXXX -> XXXXX
    r_v5 := cU_0011_a - cS_0011; chk(r_v5, "00000", "- US>V aligned0");  -- :1075 len=5 conv 00011,00011 -> 00000
    r_v5 := cU_1111 - cS_1111; chk(r_v5, "10000", "- US>V aligned1");  -- :1075 len=5 conv 01111,11111 -> 10000
    r_v4 := cU_101 - cS_110; chk(r_v4, "0111", "- US>V aligned2");  -- :1075 len=4 conv 0101,1110 -> 0111
    r_v5 := cU_0011 - cS_1111; chk(r_v5, "00100", "- US>V shift0");  -- :1075 len=5 conv 00011,11111 -> 00100
    r_v5 := cU_1111 - cS_110_a; chk(r_v5, "10001", "- US>V shift1");  -- :1075 len=5 conv 01111,11110 -> 10001
    r_v5 := cU_101_a - cS_00011; chk(r_v5, "00010", "- US>V shift2");  -- :1075 len=5 conv 00101,00011 -> 00010
    r_v5 := cU_H0L1 - cS_0011; chk(r_v5, "00110", "- US>V H/L");  -- :1075 len=5 conv 01001,00011 -> 00110
    r_v5 := cU_01X0 - cS_1111; chk(r_v5, "XXXXX", "- US>V meta-left");  -- :1075 len=5 conv XXXXX,11111 -> XXXXX
    r_v5 := cU_1111 - cS_0Z10; chk(r_v5, "XXXXX", "- US>V meta-right");  -- :1075 len=5 conv 01111,XXXXX -> XXXXX
    r_s5 := cS_0011_a - cU_0011; chk(std_logic_vector(r_s5), "00000", "- SU aligned0");  -- :957 len=5 conv 00011,00011 -> 00000
    r_s5 := cS_1111 - cU_1111; chk(std_logic_vector(r_s5), "10000", "- SU aligned1");  -- :957 len=5 conv 11111,01111 -> 10000
    r_s4 := cS_110 - cU_101; chk(std_logic_vector(r_s4), "1001", "- SU aligned2");  -- :957 len=4 conv 1110,0101 -> 1001
    r_s5 := cS_0011 - cU_1111; chk(std_logic_vector(r_s5), "10100", "- SU shift0");  -- :957 len=5 conv 00011,01111 -> 10100
    r_s4 := cS_1111 - cU_101_a; chk(std_logic_vector(r_s4), "1010", "- SU shift1");  -- :957 len=4 conv 1111,0101 -> 1010
    r_s6 := cS_110_a - cU_01111; chk(std_logic_vector(r_s6), "101111", "- SU shift2");  -- :957 len=6 conv 111110,001111 -> 101111
    r_s5 := cS_H0L1 - cU_0011; chk(std_logic_vector(r_s5), "10110", "- SU H/L");  -- :957 len=5 conv 11001,00011 -> 10110
    r_s5 := cS_0Z10 - cU_1111; chk(std_logic_vector(r_s5), "XXXXX", "- SU meta-left");  -- :957 len=5 conv XXXXX,01111 -> XXXXX
    r_s5 := cS_1111 - cU_01X0; chk(std_logic_vector(r_s5), "XXXXX", "- SU meta-right");  -- :957 len=5 conv 11111,XXXXX -> XXXXX
    r_v5 := cS_0011_a - cU_0011; chk(r_v5, "00000", "- SU>V aligned0");  -- :1086 len=5 conv 00011,00011 -> 00000
    r_v5 := cS_1111 - cU_1111; chk(r_v5, "10000", "- SU>V aligned1");  -- :1086 len=5 conv 11111,01111 -> 10000
    r_v4 := cS_110 - cU_101; chk(r_v4, "1001", "- SU>V aligned2");  -- :1086 len=4 conv 1110,0101 -> 1001
    r_v5 := cS_0011 - cU_1111; chk(r_v5, "10100", "- SU>V shift0");  -- :1086 len=5 conv 00011,01111 -> 10100
    r_v4 := cS_1111 - cU_101_a; chk(r_v4, "1010", "- SU>V shift1");  -- :1086 len=4 conv 1111,0101 -> 1010
    r_v6 := cS_110_a - cU_01111; chk(r_v6, "101111", "- SU>V shift2");  -- :1086 len=6 conv 111110,001111 -> 101111
    r_v5 := cS_H0L1 - cU_0011; chk(r_v5, "10110", "- SU>V H/L");  -- :1086 len=5 conv 11001,00011 -> 10110
    r_v5 := cS_0Z10 - cU_1111; chk(r_v5, "XXXXX", "- SU>V meta-left");  -- :1086 len=5 conv XXXXX,01111 -> XXXXX
    r_v5 := cS_1111 - cU_01X0; chk(r_v5, "XXXXX", "- SU>V meta-right");  -- :1086 len=5 conv 11111,XXXXX -> XXXXX
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
