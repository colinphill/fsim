-- fsim: top=e2_audit_float_3(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- native "+", "-", "*", "/" (add, subtract, multiply, divide) with run-time
-- operands against the package body (float_generic_pkg-body.vhdl, ":<line>"):
-- ordinary values, rounding ties, zeros, infinities, NaN results (the body's
-- qnanfp pattern 7F800001), denormals, overflow, mixed REAL/INTEGER operands and
-- metavalues. Operands are bit-string literals; the expected result of
-- ordinary values is the exact result rounded to nearest-even through the
-- guard/sticky algorithm of normalize :411-496 and check_round :197-233.
-- (part 2 of 3)
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_3 is
end entity e2_audit_float_3;

architecture t of e2_audit_float_3 is
begin
  process
    variable ok : boolean := true;
    variable x, y, z, m : float32;
    variable r  : real;
    variable i  : integer;
    variable bl : boolean;
    variable u  : std_ulogic;
    variable b  : std_ulogic_vector(31 downto 0);
  begin
    -- mul -max*2
    -- overflow -> -inf
    x := x"FF7FFFFF";
    y := x"40000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float3: mul -max*2 got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- mul mind*2
    -- denormal operand, shifty=23: rexpon=-127+0-23+1=-149, product bit 26 -> denormal branch shiftr=22 -> 00000002
    x := x"00000001";
    y := x"40000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"00000002" report "float3: mul mind*2 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000002";
    -- mul mind*0.5
    -- rexpon=-151: denormal branch shiftr=24; remainder 100, fract_in 0, sticky 0 -> tie to even -> 00000000
    x := x"00000001";
    y := x"3F000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float3: mul mind*0.5 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- mul mind*1.5
    -- rexpon=-150, shiftr=23; remainder 100, fract_in 1 -> round up -> 00000002
    x := x"00000001";
    y := x"3FC00000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"00000002" report "float3: mul mind*1.5 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000002";
    -- mul 0.1f*0.2f
    -- product 13421773**2*2**-53 rounded by the guard algorithm (RNE) -> 3CA3D70B
    x := x"3DCCCCCD";
    y := x"3E4CCCCD";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"3CA3D70B" report "float3: mul 0.1f*0.2f got " & to_hstring(b) severity error;
    ok := ok and b = x"3CA3D70B";
    -- mul 1.5*1.5
    -- -> 2.25
    x := x"3FC00000";
    y := x"3FC00000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"40100000" report "float3: mul 1.5*1.5 got " & to_hstring(b) severity error;
    ok := ok and b = x"40100000";
    -- ==== divide (/) :1129-1276 ====
    -- div 6/3
    -- exact -> 2.0
    x := x"40C00000";
    y := x"40400000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"40000000" report "float3: div 6/3 got " & to_hstring(b) severity error;
    ok := ok and b = x"40000000";
    -- div 1/3
    -- quotient 1.0101..b*2**-2: dropped bits 1010.. > half -> round up -> 3EAAAAAB
    x := x"3F800000";
    y := x"40400000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"3EAAAAAB" report "float3: div 1/3 got " & to_hstring(b) severity error;
    ok := ok and b = x"3EAAAAAB";
    -- div 1/0
    -- divide by zero: report severity error (:1185-1187), result +inf with sign l xor r (:1189-1193)
    x := x"3F800000";
    y := x"00000000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float3: div 1/0 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- div -1/0
    -- -> -inf
    x := x"BF800000";
    y := x"00000000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float3: div -1/0 got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- div 1/-0
    -- sign l xor r -> -inf
    x := x"3F800000";
    y := x"80000000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float3: div 1/-0 got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- div 0/0
    -- 0/0 -> qnanfp (:1178-1183) -> 7F800001
    x := x"00000000";
    y := x"00000000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float3: div 0/0 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- div inf/inf
    -- inf/inf -> qnanfp (:1166-1171) -> 7F800001
    x := x"7F800000";
    y := x"7F800000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float3: div inf/inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- div 5/inf
    -- x/inf = 0 with sign l xor r (:1172-1177) -> +0
    x := x"40A00000";
    y := x"7F800000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float3: div 5/inf got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- div -5/inf
    -- -> -0
    x := x"C0A00000";
    y := x"7F800000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float3: div -5/inf got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- div inf/5
    -- inf/x = inf (:1202-1206)
    x := x"7F800000";
    y := x"40A00000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float3: div inf/5 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- div inf/-5
    -- -> -inf
    x := x"7F800000";
    y := x"C0A00000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float3: div inf/-5 got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- div 0/5
    -- 0/x = 0 (:1207-1211)
    x := x"00000000";
    y := x"40A00000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float3: div 0/5 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- div -0/5
    -- -> -0
    x := x"80000000";
    y := x"40A00000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float3: div -0/5 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- div 0/-5
    -- -> -0
    x := x"00000000";
    y := x"C0A00000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float3: div 0/-5 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- div NaN/1
    -- lfptype nan -> qnanfp (:1198-1201)
    x := x"7FC00000";
    y := x"3F800000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float3: div NaN/1 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- div 1/NaN
    -- rfptype nan -> qnanfp (:1162-1165)
    x := x"3F800000";
    y := x"7FC00000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float3: div 1/NaN got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- div NaN/0
    -- rfptype zero and lfptype nan -> qnanfp (:1178-1183)
    x := x"7FC00000";
    y := x"00000000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float3: div NaN/0 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- div max/0.5
    -- overflow -> +inf
    x := x"7F7FFFFF";
    y := x"3F000000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float3: div max/0.5 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- div minnorm/2
    -- 2**-126/2 = 2**-127: rexpon=-129, shiftr 2 -> denormal 00400000
    x := x"00800000";
    y := x"40000000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"00400000" report "float3: div minnorm/2 got " & to_hstring(b) severity error;
    ok := ok and b = x"00400000";
    -- div 10/3
    -- RNE of 10/3 -> 40555555
    x := x"41200000";
    y := x"40400000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"40555555" report "float3: div 10/3 got " & to_hstring(b) severity error;
    ok := ok and b = x"40555555";
    -- ==== mixed REAL / INTEGER operands :3752-3857 (add(l, to_float(r, l'high, -l'low)) etc.) ====
    -- x+1
    -- 3.0 + 1 -> 4.0
    x := x"40400000";
    z := x + 1;
    b := std_ulogic_vector(z);
    assert b = x"40800000" report "float3: x+1 got " & to_hstring(b) severity error;
    ok := ok and b = x"40800000";
    -- 1+x
    -- -> 4.0
    x := x"40400000";
    z := 1 + x;
    b := std_ulogic_vector(z);
    assert b = x"40800000" report "float3: 1+x got " & to_hstring(b) severity error;
    ok := ok and b = x"40800000";
    -- x*2.5
    -- -> 7.5
    x := x"40400000";
    z := x * 2.5;
    b := std_ulogic_vector(z);
    assert b = x"40F00000" report "float3: x*2.5 got " & to_hstring(b) severity error;
    ok := ok and b = x"40F00000";
    -- x/4
    -- -> 0.75
    x := x"40400000";
    z := x / 4;
    b := std_ulogic_vector(z);
    assert b = x"3F400000" report "float3: x/4 got " & to_hstring(b) severity error;
    ok := ok and b = x"3F400000";
    -- x-0.5
    -- -> 2.5
    x := x"40400000";
    z := x - 0.5;
    b := std_ulogic_vector(z);
    assert b = x"40200000" report "float3: x-0.5 got " & to_hstring(b) severity error;
    ok := ok and b = x"40200000";
    -- 10/x
    -- RNE of 10/3 -> 40555555
    x := x"40400000";
    z := 10 / x;
    b := std_ulogic_vector(z);
    assert b = x"40555555" report "float3: 10/x got " & to_hstring(b) severity error;
    ok := ok and b = x"40555555";
    -- 0.1+x
    -- to_float(0.1)=3DCCCCCD + 3.0 -> RNE of exact sum -> 40466666
    x := x"40400000";
    z := 0.1 + x;
    b := std_ulogic_vector(z);
    assert b = x"40466666" report "float3: 0.1+x got " & to_hstring(b) severity error;
    ok := ok and b = x"40466666";
    -- ==== metavalues ====
    -- any bit outside 0/1/L/H makes to_01(x,'X') return all 'X', Classfp isx, and add/multiply/divide return all 'X' (:755, :924, :1161, :1197)
    -- add with 'X' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'X';
    y := x"40000000";
    z := m + y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float3: add with 'X' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- mul with 'X' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'X';
    y := x"40000000";
    z := m * y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float3: mul with 'X' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- div with 'X' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'X';
    y := x"40000000";
    z := m / y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float3: div with 'X' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- add with 'U' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'U';
    y := x"40000000";
    z := m + y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float3: add with 'U' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- mul with 'U' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'U';
    y := x"40000000";
    z := m * y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float3: mul with 'U' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- div with 'U' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'U';
    y := x"40000000";
    z := m / y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float3: div with 'U' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- add with 'Z' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"40000000";
    z := m + y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float3: add with 'Z' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
