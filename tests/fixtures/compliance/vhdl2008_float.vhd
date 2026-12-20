-- fsim: top=e2_audit_float_2(t) top=e2_audit_float_4(t) top=e2_audit_float_5(t) top=e2_audit_float_6(t) top=e2_audit_float_7(t) top=e2_audit_float_8(t) top=e2_audit_float_9(t) top=e3_float_local_instance(test) top=vhdl_floating_subtype_default_left_20261127(sim) top=vhdl_floating_subtype_variable_default_left_20261127(sim) top=vhdl_floating_type_constant_bounds(sim) top=be_r5_vhdl_folded_constant_runtime_index(a) top=bf_vhdl_folded_call_deferred_actual_check(sim) top=bf_vhdl_force_out_driven_signal top=bf_vhdl_force_resolved_signals top=bf_vhdl_forced_wide_ports top=be_r5_vhdl_formal_conversion_constant_result(sim) top=k2_formal_package_types(a) top=formal_element_constraints(sim) top=bf_vhdl_forwarded_string_formal_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== e2_audit_float_2 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- native "+", "-", "*", "/" (add, subtract, multiply, divide) with run-time
-- operands against the package body (float_generic_pkg-body.vhdl, ":<line>"):
-- ordinary values, rounding ties, zeros, infinities, NaN results (the body's
-- qnanfp pattern 7F800001), denormals, overflow, mixed REAL/INTEGER operands and
-- metavalues. Operands are bit-string literals; the expected result of
-- ordinary values is the exact result rounded to nearest-even through the
-- guard/sticky algorithm of normalize :411-496 and check_round :197-233.
-- (part 1 of 3)
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_2 is
end entity e2_audit_float_2;

architecture t of e2_audit_float_2 is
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
    -- ==== add (+) :723-872 ====
    -- add 3+2
    -- ordinary exact sum -> 5.0 = 40A00000
    x := x"40400000";
    y := x"40000000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"40A00000" report "float2: add 3+2 got " & to_hstring(b) severity error;
    ok := ok and b = x"40A00000";
    -- add 0.1f+0.2f
    -- exact sum 40265319*2**-27 needs 26 bits: dropped bits 11 (.75) > half -> round up -> 3E99999A
    x := x"3DCCCCCD";
    y := x"3E4CCCCD";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"3E99999A" report "float2: add 0.1f+0.2f got " & to_hstring(b) severity error;
    ok := ok and b = x"3E99999A";
    -- add 3+(-3)
    -- ufract = 0 -> sign := '0' (:857) -> +0
    x := x"40400000";
    y := x"C0400000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float2: add 3+(-3) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- add -0+-0
    -- both neg_zero -> neg_zerofp (:770-772)
    x := x"80000000";
    y := x"80000000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float2: add -0+-0 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- add +0+-0
    -- general path, ufract = 0 -> sign '0' -> +0
    x := x"00000000";
    y := x"80000000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float2: add +0+-0 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- add inf+(-inf)
    -- pos_inf with neg_inf -> qnanfp (:757-763) -> 7F800001
    x := x"7F800000";
    y := x"FF800000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: add inf+(-inf) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- add inf+1
    -- pos_inf operand -> pos_inffp (:764-766)
    x := x"7F800000";
    y := x"3F800000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float2: add inf+1 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- add -inf+1
    -- neg_inf operand -> neg_inffp (:767-769)
    x := x"FF800000";
    y := x"3F800000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float2: add -inf+1 got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- add NaN+1
    -- nan operand -> qnanfp (:757-763) -> 7F800001
    x := x"7FC00000";
    y := x"3F800000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: add NaN+1 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- add 1+qNaN
    -- quiet_nan operand -> qnanfp -> 7F800001
    x := x"3F800000";
    y := x"7F800001";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: add 1+qNaN got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- add NaN+inf
    -- the NaN test precedes the infinity tests -> 7F800001
    x := x"7FC00000";
    y := x"7F800000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: add NaN+inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- add max+max
    -- exponent overflow in normalize :452-453 -> pos_inffp, sign from the operands
    x := x"7F7FFFFF";
    y := x"7F7FFFFF";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float2: add max+max got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- add -max+-max
    -- -> neg infinity (sign applied at the end of normalize)
    x := x"FF7FFFFF";
    y := x"FF7FFFFF";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float2: add -max+-max got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- add mind+mind
    -- denormal sum: ufract=16, exp=-149 -> denormal branch :443-451, shiftr 0 -> 00000002
    x := x"00000001";
    y := x"00000001";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"00000002" report "float2: add mind+mind got " & to_hstring(b) severity error;
    ok := ok and b = x"00000002";
    -- add maxdenorm+mind
    -- 2**23 ulps = smallest normal: ufract bit 26, exp=-127 not <= -128 -> normal field 01 -> 00800000
    x := x"007FFFFF";
    y := x"00000001";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"00800000" report "float2: add maxdenorm+mind got " & to_hstring(b) severity error;
    ok := ok and b = x"00800000";
    -- add 1+2**-24
    -- shiftx=24: fracts=4 (bit 2), remainder 100 and fract_in 0 -> tie, no round (check_round :197-241) -> 3F800000
    x := x"3F800000";
    y := x"33800000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"3F800000" report "float2: add 1+2**-24 got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800000";
    -- add 1+1.5*2**-24
    -- shiftx=24: fracts=6, remainder 110 -> round up -> 3F800001
    x := x"3F800000";
    y := x"33C00000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"3F800001" report "float2: add 1+1.5*2**-24 got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800001";
    -- add 1+2**-30
    -- shiftx 30 > fractr'high(27): fracts 0, sticky = or(fractr) = 1 -> remainder 000 + sticky: round bit 0 -> 3F800000
    x := x"3F800000";
    y := x"30800000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"3F800000" report "float2: add 1+2**-30 got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800000";
    -- ==== subtract (-) :874-892, add(l, -r) ====
    -- sub 5-3
    -- -> 2.0
    x := x"40A00000";
    y := x"40400000";
    z := x - y;
    b := std_ulogic_vector(z);
    assert b = x"40000000" report "float2: sub 5-3 got " & to_hstring(b) severity error;
    ok := ok and b = x"40000000";
    -- sub 3-3
    -- add(3,-3): ufract 0 -> +0
    x := x"40400000";
    y := x"40400000";
    z := x - y;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float2: sub 3-3 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- sub -0-+0
    -- negr = -(+0) = -0 (:707-721); add(-0,-0) -> -0
    x := x"80000000";
    y := x"00000000";
    z := x - y;
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float2: sub -0-+0 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- sub +0-+0
    -- negr = -0; add(+0,-0) -> +0
    x := x"00000000";
    y := x"00000000";
    z := x - y;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float2: sub +0-+0 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- sub inf-inf
    -- add(inf,-inf) -> qnanfp 7F800001
    x := x"7F800000";
    y := x"7F800000";
    z := x - y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: sub inf-inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- sub 1-1.5*2**-25
    -- 1 - 0.75*2**-24 lies 0.25 ulp (2**-24 spacing below 1) from 3F7FFFFF and 0.75 ulp from 1.0 -> round to nearest -> 3F7FFFFF
    x := x"3F800000";
    y := x"33400000";
    z := x - y;
    b := std_ulogic_vector(z);
    assert b = x"3F7FFFFF" report "float2: sub 1-1.5*2**-25 got " & to_hstring(b) severity error;
    ok := ok and b = x"3F7FFFFF";
    -- sub 0-1
    -- add(0,-1) = -1
    x := x"00000000";
    y := x"3F800000";
    z := x - y;
    b := std_ulogic_vector(z);
    assert b = x"BF800000" report "float2: sub 0-1 got " & to_hstring(b) severity error;
    ok := ok and b = x"BF800000";
    -- ==== unary minus :707-721 ====
    -- neg 3.0
    -- to_01(arg,'X') then only the sign bit is inverted (:707-721): 40400000 -> C0400000
    x := x"40400000";
    z := -x;
    b := std_ulogic_vector(z);
    assert b = x"C0400000" report "float2: neg 3.0 got " & to_hstring(b) severity error;
    ok := ok and b = x"C0400000";
    -- neg -3.0
    -- to_01(arg,'X') then only the sign bit is inverted (:707-721): C0400000 -> 40400000
    x := x"C0400000";
    z := -x;
    b := std_ulogic_vector(z);
    assert b = x"40400000" report "float2: neg -3.0 got " & to_hstring(b) severity error;
    ok := ok and b = x"40400000";
    -- neg +0
    -- to_01(arg,'X') then only the sign bit is inverted (:707-721): 00000000 -> 80000000
    x := x"00000000";
    z := -x;
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float2: neg +0 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- neg -0
    -- to_01(arg,'X') then only the sign bit is inverted (:707-721): 80000000 -> 00000000
    x := x"80000000";
    z := -x;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float2: neg -0 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- neg +inf
    -- to_01(arg,'X') then only the sign bit is inverted (:707-721): 7F800000 -> FF800000
    x := x"7F800000";
    z := -x;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float2: neg +inf got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- neg NaN
    -- to_01(arg,'X') then only the sign bit is inverted (:707-721): 7FC00000 -> FFC00000
    x := x"7FC00000";
    z := -x;
    b := std_ulogic_vector(z);
    assert b = x"FFC00000" report "float2: neg NaN got " & to_hstring(b) severity error;
    ok := ok and b = x"FFC00000";
    -- neg mind
    -- to_01(arg,'X') then only the sign bit is inverted (:707-721): 00000001 -> 80000001
    x := x"00000001";
    z := -x;
    b := std_ulogic_vector(z);
    assert b = x"80000001" report "float2: neg mind got " & to_hstring(b) severity error;
    ok := ok and b = x"80000001";
    -- ==== multiply (*) :894-1000 ====
    -- mul 3*2
    -- -> 6.0 = 40C00000
    x := x"40400000";
    y := x"40000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"40C00000" report "float2: mul 3*2 got " & to_hstring(b) severity error;
    ok := ok and b = x"40C00000";
    -- mul -0*5
    -- zero product, sign := l xor r = '1' at the end of normalize -> 80000000
    x := x"80000000";
    y := x"40A00000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float2: mul -0*5 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- mul -3*2
    -- -> -6.0
    x := x"C0400000";
    y := x"40000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"C0C00000" report "float2: mul -3*2 got " & to_hstring(b) severity error;
    ok := ok and b = x"C0C00000";
    -- mul inf*0
    -- inf * zero -> qnanfp (:930-936) -> 7F800001
    x := x"7F800000";
    y := x"00000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: mul inf*0 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- mul 0*inf
    -- zero * inf -> qnanfp -> 7F800001
    x := x"00000000";
    y := x"7F800000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: mul 0*inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- mul inf*-2
    -- x*inf = inf with sign l xor r (:937-943) -> FF800000
    x := x"7F800000";
    y := x"C0000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float2: mul inf*-2 got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- mul -inf*-inf
    -- -> +inf
    x := x"FF800000";
    y := x"FF800000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float2: mul -inf*-inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- mul NaN*1
    -- -> qnanfp 7F800001 (:925-929)
    x := x"7FC00000";
    y := x"3F800000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: mul NaN*1 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- mul max*2
    -- overflow -> +inf
    x := x"7F7FFFFF";
    y := x"40000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float2: mul max*2 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_float_4 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- native "+", "-", "*", "/" (add, subtract, multiply, divide) with run-time
-- operands against the package body (float_generic_pkg-body.vhdl, ":<line>"):
-- ordinary values, rounding ties, zeros, infinities, NaN results (the body's
-- qnanfp pattern 7F800001), denormals, overflow, mixed REAL/INTEGER operands and
-- metavalues. Operands are bit-string literals; the expected result of
-- ordinary values is the exact result rounded to nearest-even through the
-- guard/sticky algorithm of normalize :411-496 and check_round :197-233.
-- (part 3 of 3)
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_4 is
end entity e2_audit_float_4;

architecture t of e2_audit_float_4 is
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
    -- mul with 'Z' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"40000000";
    z := m * y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float4: mul with 'Z' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- div with 'Z' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"40000000";
    z := m / y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float4: div with 'Z' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- add with 'W' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'W';
    y := x"40000000";
    z := m + y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float4: add with 'W' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- mul with 'W' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'W';
    y := x"40000000";
    z := m * y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float4: mul with 'W' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- div with 'W' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'W';
    y := x"40000000";
    z := m / y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float4: div with 'W' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- add with '-' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := '-';
    y := x"40000000";
    z := m + y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float4: add with '-' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- mul with '-' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := '-';
    y := x"40000000";
    z := m * y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float4: mul with '-' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- div with '-' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := '-';
    y := x"40000000";
    z := m / y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float4: div with '-' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- add with 'X' bit, right operand
    -- result is all 'X'
    x := x"3F800000";
    m := x"40000000";
    m(3) := 'X';
    z := x + m;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float4: add with 'X' bit, right operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- 'H' and 'L' are mapped to '1'/'0' by to_01 (Classfp :601, to_X01 in add :774-784): not metavalues.
    -- add H-bit
    -- m = 3F800000 with fraction MSB 'H' reads as 3FC00000 = 1.5; 1.5 + 2.0 = 3.5 -> 40600000
    m := x"3F800000";
    m(-1) := 'H';
    y := x"40000000";
    z := m + y;
    b := std_ulogic_vector(z);
    assert b = x"40600000" report "float4: add H-bit got " & to_hstring(b) severity error;
    ok := ok and b = x"40600000";
    -- add L-bit
    -- m = 3FC00000 with fraction MSB 'L' reads as 3F800000 = 1.0; 1.0 + 2.0 = 3.0 -> 40400000
    m := x"3FC00000";
    m(-1) := 'L';
    y := x"40000000";
    z := m + y;
    b := std_ulogic_vector(z);
    assert b = x"40400000" report "float4: add L-bit got " & to_hstring(b) severity error;
    ok := ok and b = x"40400000";
    -- mul H-bit
    -- 1.5 * 2.0 = 3.0 -> 40400000
    m := x"3F800000";
    m(-1) := 'H';
    y := x"40000000";
    z := m * y;
    b := std_ulogic_vector(z);
    assert b = x"40400000" report "float4: mul H-bit got " & to_hstring(b) severity error;
    ok := ok and b = x"40400000";
    -- div L-bit
    -- 1.0 / 2.0 = 0.5 -> 3F000000
    m := x"3FC00000";
    m(-1) := 'L';
    y := x"40000000";
    z := m / y;
    b := std_ulogic_vector(z);
    assert b = x"3F000000" report "float4: div L-bit got " & to_hstring(b) severity error;
    ok := ok and b = x"3F000000";
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_float_5 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- native relational operators and eq/ne/lt/le/gt/ge with run-time operands
-- against the package body (float_generic_pkg-body.vhdl, ":<line>"): eq :1834,
-- lt :1877, gt :1941, ne :2007, le :2028, ge :2049, Unordered :4888,
-- Classfp :585, mixed REAL/INTEGER overloads :3920-4085. Zeros compare equal,
-- -0 < +0 and +0 > -0 are false, any NaN/metavalue operand is unordered (all
-- relations false except "/=").
-- (part 1 of 3)
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_5 is
end entity e2_audit_float_5;

architecture t of e2_audit_float_5 is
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
    -- ==== equality eq :1834-1875 ====
    -- 1 = 1
    -- equal bit patterns
    x := x"3F800000";
    y := x"3F800000";
    bl := x = y;
    assert bl = true report "float5: 1 = 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1 = 2
    -- different
    x := x"3F800000";
    y := x"40000000";
    bl := x = y;
    assert bl = false report "float5: 1 = 2 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- +0 = -0
    -- both zero classes -> is_equal true (:1854)
    x := x"00000000";
    y := x"80000000";
    bl := x = y;
    assert bl = true report "float5: +0 = -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -0 = +0
    -- -> true
    x := x"80000000";
    y := x"00000000";
    bl := x = y;
    assert bl = true report "float5: -0 = +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- NaN = NaN
    -- Unordered true -> is_equal and not is_unordered = false (:1874)
    x := x"7FC00000";
    y := x"7FC00000";
    bl := x = y;
    assert bl = false report "float5: NaN = NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- inf = inf
    -- equal resized patterns, ordered
    x := x"7F800000";
    y := x"7F800000";
    bl := x = y;
    assert bl = true report "float5: inf = inf got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -inf = inf
    -- different sign
    x := x"FF800000";
    y := x"7F800000";
    bl := x = y;
    assert bl = false report "float5: -inf = inf got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- mind = mind
    -- denormals compare by pattern
    x := x"00000001";
    y := x"00000001";
    bl := x = y;
    assert bl = true report "float5: mind = mind got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- mind = +0
    -- denormal vs zero
    x := x"00000001";
    y := x"00000000";
    bl := x = y;
    assert bl = false report "float5: mind = +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- qNaN = 1
    -- unordered
    x := x"7F800001";
    y := x"3F800000";
    bl := x = y;
    assert bl = false report "float5: qNaN = 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== inequality ne :2007-2026 ====
    -- 1 /= 2
    -- not equal
    x := x"3F800000";
    y := x"40000000";
    bl := x /= y;
    assert bl = true report "float5: 1 /= 2 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1 /= 1
    -- equal
    x := x"3F800000";
    y := x"3F800000";
    bl := x /= y;
    assert bl = false report "float5: 1 /= 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- +0 /= -0
    -- zeros equal
    x := x"00000000";
    y := x"80000000";
    bl := x /= y;
    assert bl = false report "float5: +0 /= -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- NaN /= NaN
    -- not (is_equal and not unordered) = true (:2025)
    x := x"7FC00000";
    y := x"7FC00000";
    bl := x /= y;
    assert bl = true report "float5: NaN /= NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- NaN /= 1
    -- unordered -> true
    x := x"7FC00000";
    y := x"3F800000";
    bl := x /= y;
    assert bl = true report "float5: NaN /= 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1 /= qNaN
    -- unordered -> true
    x := x"3F800000";
    y := x"7F800001";
    bl := x /= y;
    assert bl = true report "float5: 1 /= qNaN got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- inf /= inf
    -- equal
    x := x"7F800000";
    y := x"7F800000";
    bl := x /= y;
    assert bl = false report "float5: inf /= inf got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== less than lt :1877-1939 ====
    -- 1 < 2
    -- same sign, exponent field smaller (:1917)
    x := x"3F800000";
    y := x"40000000";
    bl := x < y;
    assert bl = true report "float5: 1 < 2 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 2 < 1
    -- exponent larger
    x := x"40000000";
    y := x"3F800000";
    bl := x < y;
    assert bl = false report "float5: 2 < 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -1 < 1
    -- signs differ: '1' > '0' (:1928)
    x := x"BF800000";
    y := x"3F800000";
    bl := x < y;
    assert bl = true report "float5: -1 < 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1 < -1
    -- signs differ: '0' > '1' false
    x := x"3F800000";
    y := x"BF800000";
    bl := x < y;
    assert bl = false report "float5: 1 < -1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -2 < -1
    -- both negative: expl > expr (:1919)
    x := x"C0000000";
    y := x"BF800000";
    bl := x < y;
    assert bl = true report "float5: -2 < -1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -1 < -2
    -- both negative, expl < expr
    x := x"BF800000";
    y := x"C0000000";
    bl := x < y;
    assert bl = false report "float5: -1 < -2 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -0 < +0
    -- neg_zero and pos_zero -> false (:1926)
    x := x"80000000";
    y := x"00000000";
    bl := x < y;
    assert bl = false report "float5: -0 < +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- +0 < -0
    -- '0' > '1' false
    x := x"00000000";
    y := x"80000000";
    bl := x < y;
    assert bl = false report "float5: +0 < -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -0 < 1
    -- signs differ and not (neg_zero,pos_zero): '1' > '0' true
    x := x"80000000";
    y := x"3F800000";
    bl := x < y;
    assert bl = true report "float5: -0 < 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -1 < +0
    -- signs differ: true
    x := x"BF800000";
    y := x"00000000";
    bl := x < y;
    assert bl = true report "float5: -1 < +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- +0 < 1
    -- same sign, exponent 0 < 127
    x := x"00000000";
    y := x"3F800000";
    bl := x < y;
    assert bl = true report "float5: +0 < 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- +0 < -1
    -- signs differ
    x := x"00000000";
    y := x"BF800000";
    bl := x < y;
    assert bl = false report "float5: +0 < -1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- mind < minn
    -- exponent field 0 < 1
    x := x"00000001";
    y := x"00800000";
    bl := x < y;
    assert bl = true report "float5: mind < minn got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- minn < mind
    -- exponent larger
    x := x"00800000";
    y := x"00000001";
    bl := x < y;
    assert bl = false report "float5: minn < mind got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- max < inf
    -- exponent FE < FF
    x := x"7F7FFFFF";
    y := x"7F800000";
    bl := x < y;
    assert bl = true report "float5: max < inf got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -inf < -max
    -- both negative: expl FF > FE
    x := x"FF800000";
    y := x"FF7FFFFF";
    bl := x < y;
    assert bl = true report "float5: -inf < -max got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- inf < inf
    -- equal
    x := x"7F800000";
    y := x"7F800000";
    bl := x < y;
    assert bl = false report "float5: inf < inf got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- NaN < 1
    -- unordered
    x := x"7FC00000";
    y := x"3F800000";
    bl := x < y;
    assert bl = false report "float5: NaN < 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 1 < NaN
    -- unordered
    x := x"3F800000";
    y := x"7FC00000";
    bl := x < y;
    assert bl = false report "float5: 1 < NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 1.25 < 1.5
    -- equal exponents, fraction 200000 < 400000 (:1911)
    x := x"3FA00000";
    y := x"3FC00000";
    bl := x < y;
    assert bl = true report "float5: 1.25 < 1.5 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1.5 < 1.25
    -- fraction larger
    x := x"3FC00000";
    y := x"3FA00000";
    bl := x < y;
    assert bl = false report "float5: 1.5 < 1.25 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -1.25 < -1.5
    -- negative: fractl > fractr is false (:1913)
    x := x"BFA00000";
    y := x"BFC00000";
    bl := x < y;
    assert bl = false report "float5: -1.25 < -1.5 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -1.5 < -1.25
    -- negative: fractl > fractr
    x := x"BFC00000";
    y := x"BFA00000";
    bl := x < y;
    assert bl = true report "float5: -1.5 < -1.25 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -0 < -mind
    -- both negative: fractl 0 > fractr 1 false
    x := x"80000000";
    y := x"80000001";
    bl := x < y;
    assert bl = false report "float5: -0 < -mind got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -mind < -0
    -- both negative: fractl 1 > fractr 0 true
    x := x"80000001";
    y := x"80000000";
    bl := x < y;
    assert bl = true report "float5: -mind < -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- ==== greater than gt :1941-2005 ====
    -- 2 > 1
    -- exponent larger
    x := x"40000000";
    y := x"3F800000";
    bl := x > y;
    assert bl = true report "float5: 2 > 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1 > 2
    -- exponent smaller
    x := x"3F800000";
    y := x"40000000";
    bl := x > y;
    assert bl = false report "float5: 1 > 2 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- +0 > -0
    -- pos_zero and neg_zero -> false (:1991)
    x := x"00000000";
    y := x"80000000";
    bl := x > y;
    assert bl = false report "float5: +0 > -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -0 > +0
    -- signs differ, not (pos_zero,neg_zero): '1' < '0' false
    x := x"80000000";
    y := x"00000000";
    bl := x > y;
    assert bl = false report "float5: -0 > +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_float_6 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- native relational operators and eq/ne/lt/le/gt/ge with run-time operands
-- against the package body (float_generic_pkg-body.vhdl, ":<line>"): eq :1834,
-- lt :1877, gt :1941, ne :2007, le :2028, ge :2049, Unordered :4888,
-- Classfp :585, mixed REAL/INTEGER overloads :3920-4085. Zeros compare equal,
-- -0 < +0 and +0 > -0 are false, any NaN/metavalue operand is unordered (all
-- relations false except "/=").
-- (part 2 of 3)
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_6 is
end entity e2_audit_float_6;

architecture t of e2_audit_float_6 is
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
    -- 1 > -0
    -- signs differ: '0' < '1' true
    x := x"3F800000";
    y := x"80000000";
    bl := x > y;
    assert bl = true report "float6: 1 > -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -0 > -1
    -- both negative: expl 0 < expr 127 (:1984)
    x := x"80000000";
    y := x"BF800000";
    bl := x > y;
    assert bl = true report "float6: -0 > -1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- NaN > NaN
    -- unordered
    x := x"7FC00000";
    y := x"7FC00000";
    bl := x > y;
    assert bl = false report "float6: NaN > NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 1 > qNaN
    -- unordered
    x := x"3F800000";
    y := x"7F800001";
    bl := x > y;
    assert bl = false report "float6: 1 > qNaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- inf > max
    -- exponent FF > FE
    x := x"7F800000";
    y := x"7F7FFFFF";
    bl := x > y;
    assert bl = true report "float6: inf > max got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -max > -inf
    -- both negative: expl FE < FF
    x := x"FF7FFFFF";
    y := x"FF800000";
    bl := x > y;
    assert bl = true report "float6: -max > -inf got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1.5 > 1.25
    -- fraction larger
    x := x"3FC00000";
    y := x"3FA00000";
    bl := x > y;
    assert bl = true report "float6: 1.5 > 1.25 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -1.5 > -1.25
    -- negative: fractl < fractr false
    x := x"BFC00000";
    y := x"BFA00000";
    bl := x > y;
    assert bl = false report "float6: -1.5 > -1.25 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- mind > +0
    -- exponents equal (0), fractl 1 > fractr 0
    x := x"00000001";
    y := x"00000000";
    bl := x > y;
    assert bl = true report "float6: mind > +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- ==== less or equal le :2028-2047 (not gt and not unordered) ====
    -- 1 <= 1
    -- not gt
    x := x"3F800000";
    y := x"3F800000";
    bl := x <= y;
    assert bl = true report "float6: 1 <= 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1 <= 2
    -- not gt
    x := x"3F800000";
    y := x"40000000";
    bl := x <= y;
    assert bl = true report "float6: 1 <= 2 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 2 <= 1
    -- gt
    x := x"40000000";
    y := x"3F800000";
    bl := x <= y;
    assert bl = false report "float6: 2 <= 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- +0 <= -0
    -- gt(+0,-0) false -> true
    x := x"00000000";
    y := x"80000000";
    bl := x <= y;
    assert bl = true report "float6: +0 <= -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -0 <= +0
    -- gt(-0,+0) false -> true
    x := x"80000000";
    y := x"00000000";
    bl := x <= y;
    assert bl = true report "float6: -0 <= +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- NaN <= 1
    -- unordered
    x := x"7FC00000";
    y := x"3F800000";
    bl := x <= y;
    assert bl = false report "float6: NaN <= 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 1 <= NaN
    -- unordered
    x := x"3F800000";
    y := x"7FC00000";
    bl := x <= y;
    assert bl = false report "float6: 1 <= NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- inf <= inf
    -- not gt
    x := x"7F800000";
    y := x"7F800000";
    bl := x <= y;
    assert bl = true report "float6: inf <= inf got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- ==== greater or equal ge :2049-2068 (not lt and not unordered) ====
    -- 1 >= 1
    -- not lt
    x := x"3F800000";
    y := x"3F800000";
    bl := x >= y;
    assert bl = true report "float6: 1 >= 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 2 >= 1
    -- not lt
    x := x"40000000";
    y := x"3F800000";
    bl := x >= y;
    assert bl = true report "float6: 2 >= 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1 >= 2
    -- lt
    x := x"3F800000";
    y := x"40000000";
    bl := x >= y;
    assert bl = false report "float6: 1 >= 2 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- +0 >= -0
    -- lt(+0,-0) false -> true
    x := x"00000000";
    y := x"80000000";
    bl := x >= y;
    assert bl = true report "float6: +0 >= -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -0 >= +0
    -- lt(-0,+0) false -> true
    x := x"80000000";
    y := x"00000000";
    bl := x >= y;
    assert bl = true report "float6: -0 >= +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- NaN >= NaN
    -- unordered
    x := x"7FC00000";
    y := x"7FC00000";
    bl := x >= y;
    assert bl = false report "float6: NaN >= NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -inf >= inf
    -- lt
    x := x"FF800000";
    y := x"7F800000";
    bl := x >= y;
    assert bl = false report "float6: -inf >= inf got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- inf >= NaN
    -- unordered
    x := x"7F800000";
    y := x"7FC00000";
    bl := x >= y;
    assert bl = false report "float6: inf >= NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== function forms eq/ne/lt/le/gt/ge (same bodies, default check_error/denormalize) ====
    -- 3 = 3 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"40400000";
    y := x"40400000";
    bl := eq(x, y);
    assert bl = true report "float6: 3 = 3 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 3 /= 3 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"40400000";
    y := x"40400000";
    bl := ne(x, y);
    assert bl = false report "float6: 3 /= 3 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 2 < 3 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"40000000";
    y := x"40400000";
    bl := lt(x, y);
    assert bl = true report "float6: 2 < 3 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 3 <= 2 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"40400000";
    y := x"40000000";
    bl := le(x, y);
    assert bl = false report "float6: 3 <= 2 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 3 > 2 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"40400000";
    y := x"40000000";
    bl := gt(x, y);
    assert bl = true report "float6: 3 > 2 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 2 >= 3 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"40000000";
    y := x"40400000";
    bl := ge(x, y);
    assert bl = false report "float6: 2 >= 3 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- NaN = NaN (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"7FC00000";
    y := x"7FC00000";
    bl := eq(x, y);
    assert bl = false report "float6: NaN = NaN (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- NaN /= NaN (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"7FC00000";
    y := x"7FC00000";
    bl := ne(x, y);
    assert bl = true report "float6: NaN /= NaN (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -0 < +0 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"80000000";
    y := x"00000000";
    bl := lt(x, y);
    assert bl = false report "float6: -0 < +0 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -0 <= +0 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"80000000";
    y := x"00000000";
    bl := le(x, y);
    assert bl = true report "float6: -0 <= +0 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- ==== mixed FLOAT/REAL and FLOAT/INTEGER operators :3920-4085 (compare eq/ne/lt/le/gt/ge(l, to_float(r, l'high, -l'low))) ====
    -- x = 3.0 for all of these
    -- x = 3.0
    -- eq(x, 3.0) :3920
    x := x"40400000";
    bl := x = 3.0;
    assert bl = true report "float6: x = 3.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- x /= 3.0
    -- ne :3927
    x := x"40400000";
    bl := x /= 3.0;
    assert bl = false report "float6: x /= 3.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- x < 3
    -- lt(x, 3) :4039
    x := x"40400000";
    bl := x < 3;
    assert bl = false report "float6: x < 3 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- x <= 3
    -- le :4025
    x := x"40400000";
    bl := x <= 3;
    assert bl = true report "float6: x <= 3 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- x > 2.5
    -- gt(x, 2.5) :3948
    x := x"40400000";
    bl := x > 2.5;
    assert bl = true report "float6: x > 2.5 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- x >= 3.5
    -- ge :3934
    x := x"40400000";
    bl := x >= 3.5;
    assert bl = false report "float6: x >= 3.5 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 3 = x
    -- eq(3, x) :4046
    x := x"40400000";
    bl := 3 = x;
    assert bl = true report "float6: 3 = x got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 2 < x
    -- lt(2, x) :4081
    x := x"40400000";
    bl := 2 < x;
    assert bl = true report "float6: 2 < x got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 4 <= x
    -- le :4067
    x := x"40400000";
    bl := 4 <= x;
    assert bl = false report "float6: 4 <= x got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 2.5 >= x
    -- ge(2.5, x) :3976
    x := x"40400000";
    bl := 2.5 >= x;
    assert bl = false report "float6: 2.5 >= x got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 3.0 /= x
    -- ne(3.0, x) :3969
    x := x"40400000";
    bl := 3.0 /= x;
    assert bl = false report "float6: 3.0 /= x got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== metavalues: Classfp isx -> Unordered true -> all relations false, /= true (:4888-4902) ====
    -- meta X =
    -- 'X' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'X';
    y := x"3F800000";
    bl := m = y;
    assert bl = false report "float6: meta X = got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_float_7 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- native relational operators and eq/ne/lt/le/gt/ge with run-time operands
-- against the package body (float_generic_pkg-body.vhdl, ":<line>"): eq :1834,
-- lt :1877, gt :1941, ne :2007, le :2028, ge :2049, Unordered :4888,
-- Classfp :585, mixed REAL/INTEGER overloads :3920-4085. Zeros compare equal,
-- -0 < +0 and +0 > -0 are false, any NaN/metavalue operand is unordered (all
-- relations false except "/=").
-- (part 3 of 3)
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_7 is
end entity e2_audit_float_7;

architecture t of e2_audit_float_7 is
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
    -- meta X <
    -- 'X' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'X';
    y := x"3F800000";
    bl := m < y;
    assert bl = false report "float7: meta X < got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta X >
    -- 'X' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'X';
    y := x"3F800000";
    bl := m > y;
    assert bl = false report "float7: meta X > got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta X <=
    -- 'X' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'X';
    y := x"3F800000";
    bl := m <= y;
    assert bl = false report "float7: meta X <= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta X >=
    -- 'X' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'X';
    y := x"3F800000";
    bl := m >= y;
    assert bl = false report "float7: meta X >= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta X /=
    -- 'X' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'X';
    y := x"3F800000";
    bl := m /= y;
    assert bl = true report "float7: meta X /= got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- meta U =
    -- 'U' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'U';
    y := x"3F800000";
    bl := m = y;
    assert bl = false report "float7: meta U = got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta U <
    -- 'U' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'U';
    y := x"3F800000";
    bl := m < y;
    assert bl = false report "float7: meta U < got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta U >
    -- 'U' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'U';
    y := x"3F800000";
    bl := m > y;
    assert bl = false report "float7: meta U > got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta U <=
    -- 'U' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'U';
    y := x"3F800000";
    bl := m <= y;
    assert bl = false report "float7: meta U <= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta U >=
    -- 'U' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'U';
    y := x"3F800000";
    bl := m >= y;
    assert bl = false report "float7: meta U >= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta U /=
    -- 'U' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'U';
    y := x"3F800000";
    bl := m /= y;
    assert bl = true report "float7: meta U /= got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- meta Z =
    -- 'Z' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"3F800000";
    bl := m = y;
    assert bl = false report "float7: meta Z = got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta Z <
    -- 'Z' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"3F800000";
    bl := m < y;
    assert bl = false report "float7: meta Z < got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta Z >
    -- 'Z' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"3F800000";
    bl := m > y;
    assert bl = false report "float7: meta Z > got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta Z <=
    -- 'Z' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"3F800000";
    bl := m <= y;
    assert bl = false report "float7: meta Z <= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta Z >=
    -- 'Z' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"3F800000";
    bl := m >= y;
    assert bl = false report "float7: meta Z >= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta Z /=
    -- 'Z' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"3F800000";
    bl := m /= y;
    assert bl = true report "float7: meta Z /= got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- meta W =
    -- 'W' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'W';
    y := x"3F800000";
    bl := m = y;
    assert bl = false report "float7: meta W = got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta W <
    -- 'W' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'W';
    y := x"3F800000";
    bl := m < y;
    assert bl = false report "float7: meta W < got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta W >
    -- 'W' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'W';
    y := x"3F800000";
    bl := m > y;
    assert bl = false report "float7: meta W > got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta W <=
    -- 'W' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'W';
    y := x"3F800000";
    bl := m <= y;
    assert bl = false report "float7: meta W <= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta W >=
    -- 'W' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'W';
    y := x"3F800000";
    bl := m >= y;
    assert bl = false report "float7: meta W >= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta W /=
    -- 'W' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'W';
    y := x"3F800000";
    bl := m /= y;
    assert bl = true report "float7: meta W /= got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- meta - =
    -- '-' in the left operand: unordered
    m := x"3F800000";
    m(-5) := '-';
    y := x"3F800000";
    bl := m = y;
    assert bl = false report "float7: meta - = got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta - <
    -- '-' in the left operand: unordered
    m := x"3F800000";
    m(-5) := '-';
    y := x"3F800000";
    bl := m < y;
    assert bl = false report "float7: meta - < got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta - >
    -- '-' in the left operand: unordered
    m := x"3F800000";
    m(-5) := '-';
    y := x"3F800000";
    bl := m > y;
    assert bl = false report "float7: meta - > got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta - <=
    -- '-' in the left operand: unordered
    m := x"3F800000";
    m(-5) := '-';
    y := x"3F800000";
    bl := m <= y;
    assert bl = false report "float7: meta - <= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta - >=
    -- '-' in the left operand: unordered
    m := x"3F800000";
    m(-5) := '-';
    y := x"3F800000";
    bl := m >= y;
    assert bl = false report "float7: meta - >= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta - /=
    -- '-' in the left operand: unordered
    m := x"3F800000";
    m(-5) := '-';
    y := x"3F800000";
    bl := m /= y;
    assert bl = true report "float7: meta - /= got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- meta right
    -- 'X' in the right operand: unordered -> '=' false
    x := x"3F800000";
    m := x"3F800000";
    m(2) := 'X';
    bl := x = m;
    assert bl = false report "float7: meta right got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 'H'/'L' are read as '1'/'0' (Classfp via to_01, to_X01 in eq/lt/gt): ordinary values, not unordered
    -- H = 1.5
    -- m reads as 3FC00000: equal and ordered -> true
    m := x"3F800000";
    m(-1) := 'H';
    y := x"3FC00000";
    bl := m = y;
    assert bl = true report "float7: H = 1.5 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- H /= 1.5
    -- -> false
    m := x"3F800000";
    m(-1) := 'H';
    y := x"3FC00000";
    bl := m /= y;
    assert bl = false report "float7: H /= 1.5 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- H < 2.0
    -- m=1.5 < 2.0 -> true
    m := x"3F800000";
    m(-1) := 'H';
    y := x"3FC00000";
    x := x"40000000";
    bl := m < x;
    assert bl = true report "float7: H < 2.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- H > 1.0
    -- 1.5 > 1.0 -> true
    m := x"3F800000";
    m(-1) := 'H';
    y := x"3FC00000";
    x := x"3F800000";
    bl := m > x;
    assert bl = true report "float7: H > 1.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- L = 1.0
    -- m reads as 3F800000 -> true
    m := x"3FC00000";
    m(-1) := 'L';
    y := x"3F800000";
    bl := m = y;
    assert bl = true report "float7: L = 1.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- L <= 1.0
    -- -> true
    m := x"3FC00000";
    m(-1) := 'L';
    y := x"3F800000";
    bl := m <= y;
    assert bl = true report "float7: L <= 1.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_float_8 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- native to_real and resize with run-time operands against the package body
-- (float_generic_pkg-body.vhdl, ":<line>"): to_real :3578-3628 (zeros and NaN
-- give 0.0, infinities give REAL'high/REAL'low, denormals scale by 2**-126),
-- resize :2385-2489 with the binary32 sizes (same size: bits copied unchanged).
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_8 is
end entity e2_audit_float_8;

architecture t of e2_audit_float_8 is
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
    -- ==== to_real ====
    -- to_real 1.0
    -- normal: sign*2**exp*(1+frac) (:3607-3616) = 1.0
    x := x"3F800000";
    r := to_real(x);
    assert r = 1.0 report "float8: to_real 1.0 got " & real'image(r) severity error;
    ok := ok and r = 1.0;
    -- to_real 3.0
    -- = 3.0
    x := x"40400000";
    r := to_real(x);
    assert r = 3.0 report "float8: to_real 3.0 got " & real'image(r) severity error;
    ok := ok and r = 3.0;
    -- to_real -2.5
    -- -2.5
    x := x"C0200000";
    r := to_real(x);
    assert r = -2.5 report "float8: to_real -2.5 got " & real'image(r) severity error;
    ok := ok and r = -2.5;
    -- to_real 0.1f
    -- 0x3DCCCCCD = 13421773 * 2**-27 (exact binary32 value)
    x := x"3DCCCCCD";
    r := to_real(x);
    assert r = 13421773.0 * 2.0**(-27) report "float8: to_real 0.1f got " & real'image(r) severity error;
    ok := ok and r = 13421773.0 * 2.0**(-27);
    -- to_real max
    -- 7F7FFFFF = (2**24-1) * 2**104
    x := x"7F7FFFFF";
    r := to_real(x);
    assert r = 16777215.0 * 2.0**104 report "float8: to_real max got " & real'image(r) severity error;
    ok := ok and r = 16777215.0 * 2.0**104;
    -- to_real min normal
    -- 00800000 = 2**-126
    x := x"00800000";
    r := to_real(x);
    assert r = 2.0**(-126) report "float8: to_real min normal got " & real'image(r) severity error;
    ok := ok and r = 2.0**(-126);
    -- to_real mind
    -- denormal: sign*2**(1-127)*frac = 2**-126 * 2**-23 (:3620-3624)
    x := x"00000001";
    r := to_real(x);
    assert r = 2.0**(-149) report "float8: to_real mind got " & real'image(r) severity error;
    ok := ok and r = 2.0**(-149);
    -- to_real denormal 00400000
    -- 2**-126 * 0.5 = 2**-127
    x := x"00400000";
    r := to_real(x);
    assert r = 2.0**(-127) report "float8: to_real denormal 00400000 got " & real'image(r) severity error;
    ok := ok and r = 2.0**(-127);
    -- to_real +0
    -- pos_zero -> 0.0 (:3596-3597)
    x := x"00000000";
    r := to_real(x);
    assert r = 0.0 report "float8: to_real +0 got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    -- to_real -0
    -- neg_zero -> 0.0 (:3596-3597); compared by value
    x := x"80000000";
    r := to_real(x);
    assert r = 0.0 report "float8: to_real -0 got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    -- to_real meta X
    -- metavalue bit: Classfp isx -> 0.0 (:3596-3597)
    x := x"3F800000";
    x(-5) := 'X';
    r := to_real(x);
    assert r = 0.0 report "float8: to_real meta X got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    -- to_real meta U
    -- metavalue bit: Classfp isx -> 0.0 (:3596-3597)
    x := x"3F800000";
    x(-5) := 'U';
    r := to_real(x);
    assert r = 0.0 report "float8: to_real meta U got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    -- to_real meta Z
    -- metavalue bit: Classfp isx -> 0.0 (:3596-3597)
    x := x"3F800000";
    x(-5) := 'Z';
    r := to_real(x);
    assert r = 0.0 report "float8: to_real meta Z got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    -- to_real meta W
    -- metavalue bit: Classfp isx -> 0.0 (:3596-3597)
    x := x"3F800000";
    x(-5) := 'W';
    r := to_real(x);
    assert r = 0.0 report "float8: to_real meta W got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    -- to_real meta -
    -- metavalue bit: Classfp isx -> 0.0 (:3596-3597)
    x := x"3F800000";
    x(-5) := '-';
    r := to_real(x);
    assert r = 0.0 report "float8: to_real meta - got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    -- to_real H-bit
    -- 'H' reads as '1' (Classfp via to_01, to_X01 at :3613): 3F800000 with fraction MSB 'H' = 1.5
    x := x"3F800000";
    x(-1) := 'H';
    r := to_real(x);
    assert r = 1.5 report "float8: to_real H-bit got " & real'image(r) severity error;
    ok := ok and r = 1.5;
    -- to_real L-bit
    -- 'L' reads as '0': 3FC00000 with fraction MSB 'L' = 1.0
    x := x"3FC00000";
    x(-1) := 'L';
    r := to_real(x);
    assert r = 1.0 report "float8: to_real L-bit got " & real'image(r) severity error;
    ok := ok and r = 1.0;
    -- -0 and NaN round-trip through REAL: to_real gives +0.0/0.0, so to_float(to_real(x)) is +0
    -- to_float(to_real(-0))
    -- to_real(-0) = 0.0 (:3596-3597); to_float(0.0) = 00000000 (:2604)
    x := x"80000000";
    r := to_real(x);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float8: to_float(to_real(-0)) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- ==== resize with the binary32 sizes: same size and exponent width, so :2478-2488 copy the bits ====
    -- resize 3.0
    -- same size: result(exponent_width downto 0) := arg(...), fraction copied unchanged -> 40400000
    x := x"40400000";
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"40400000" report "float8: resize 3.0 got " & to_hstring(b) severity error;
    ok := ok and b = x"40400000";
    -- resize -0
    -- same size: result(exponent_width downto 0) := arg(...), fraction copied unchanged -> 80000000
    x := x"80000000";
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float8: resize -0 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- resize NaN
    -- same size: result(exponent_width downto 0) := arg(...), fraction copied unchanged -> 7FC00000
    x := x"7FC00000";
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7FC00000" report "float8: resize NaN got " & to_hstring(b) severity error;
    ok := ok and b = x"7FC00000";
    -- resize qNaN
    -- same size: result(exponent_width downto 0) := arg(...), fraction copied unchanged -> 7F800001
    x := x"7F800001";
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float8: resize qNaN got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- resize +inf
    -- same size: result(exponent_width downto 0) := arg(...), fraction copied unchanged -> 7F800000
    x := x"7F800000";
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float8: resize +inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- resize mind
    -- same size: result(exponent_width downto 0) := arg(...), fraction copied unchanged -> 00000001
    x := x"00000001";
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000001" report "float8: resize mind got " & to_hstring(b) severity error;
    ok := ok and b = x"00000001";
    -- resize max
    -- same size: result(exponent_width downto 0) := arg(...), fraction copied unchanged -> 7F7FFFFF
    x := x"7F7FFFFF";
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F7FFFFF" report "float8: resize max got " & to_hstring(b) severity error;
    ok := ok and b = x"7F7FFFFF";
    -- resize meta bit
    -- same size copies metavalue bits unchanged (:2478-2488): result equals the argument bit for bit
    x := x"3F800000";
    x(-5) := 'X';
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = std_ulogic_vector(x) report "float8: resize meta bit got " & to_string(b) severity error;
    ok := ok and b = std_ulogic_vector(x);
    -- resize H bit
    -- 'H' is copied as 'H', not mapped (:2478-2488)
    x := x"3F800000";
    x(-1) := 'H';
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = std_ulogic_vector(x) report "float8: resize H bit got " & to_string(b) severity error;
    ok := ok and b = std_ulogic_vector(x);
    -- resize via size_res
    -- resize(arg, size_res) with a binary32 size_res -> same bits
    x := x"40400000";
    y := x"00000000";
    z := resize(x, y);
    b := std_ulogic_vector(z);
    assert b = x"40400000" report "float8: resize via size_res got " & to_hstring(b) severity error;
    ok := ok and b = x"40400000";
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_float_9 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): native to_real of
-- a special value against the package body (float_generic_pkg-body.vhdl :3578-3628).
-- One case per fixture: a native result outside REAL ends the simulation.
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_9 is
end entity e2_audit_float_9;

architecture t of e2_audit_float_9 is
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
    -- to_real +inf
    -- pos_inf -> REAL'high (:3600-3601)
    x := x"7F800000";
    r := to_real(x);
    assert r = real'high report "float9: to_real +inf got " & real'image(r) severity error;
    ok := ok and r = real'high;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e3_float_local_instance ====
-- BD2 E3 W3: native IEEE.FLOAT_GENERIC_PKG operators called through LOCAL package
-- instances (IEEE 1076-2019 4.9) whose float_round_style, float_denormalize,
-- float_check_error and float_guard_bits differ from the defaults (the binary32
-- profile, float_exponent_width => 8 and float_fraction_width => 23, is the one the
-- native lowering implements). "+" and "*" call ADD and MULTIPLY whose trailing
-- formals default to the instance's generics, so each result differs between the
-- two instances. Expected values are derived from the package body
-- third_party/ieee-1076-2019/ieee/float_generic_pkg-body.vhdl (G.5); each check cites
-- the body lines of the algorithm it follows.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_float_types.all;

entity e3_float_local_instance is
end entity;

architecture test of e3_float_local_instance is
    package my_fx is new ieee.fixed_generic_pkg
        generic map (fixed_round_style => fixed_round,
            fixed_overflow_style => fixed_saturate,
            fixed_guard_bits => 3, no_warning => false);
    -- Truncating, no denormals, no error processing, 2 guard bits.
    package my_zero is new ieee.float_generic_pkg
        generic map (float_exponent_width => 8, float_fraction_width => 23,
            float_round_style => round_zero, float_denormalize => false,
            float_check_error => false, float_guard_bits => 2,
            no_warning => true, fixed_pkg => my_fx);
    -- The package defaults written out.
    package my_near is new ieee.float_generic_pkg
        generic map (float_exponent_width => 8, float_fraction_width => 23,
            float_round_style => round_nearest, float_denormalize => true,
            float_check_error => true, float_guard_bits => 3,
            no_warning => false, fixed_pkg => my_fx);
    -- The operators of each instance are directly visible, overloaded on its own FLOAT.
    use my_zero."+", my_zero."*";
    use my_near."+", my_near."*";
begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        -- 1.0 = 3F800000; 3 * 2**-25 = 33C00000 (0.75 ulp of 1.0);
        -- 2**-100 = 0D800000; 2**-40 = 2B800000.
        variable zone, zsmall, zp100, zp40, zsum, zprod : my_zero.float32;
        variable none, nsmall, np100, np40, nsum, nprod : my_near.float32;
    begin
        zone := x"3F800000";
        zsmall := x"33C00000";
        zp100 := x"0D800000";
        zp40 := x"2B800000";
        none := x"3F800000";
        nsmall := x"33C00000";
        np100 := x"0D800000";
        np40 := x"2B800000";

        -- my_zero: round_zero, no denormals, 2 guard bits.
        -- ADD (:705-875): the 0.75 ulp operand shifted right by 24 leaves the guard bits 11
        -- (:817-823); NORMALIZE (:393-476) calls CHECK_ROUND (:451-458; :179-221) with
        -- round_zero, which never rounds up (:216-217): the sum stays 1.0 = 3F800000.
        zsum := zone + zsmall;
        check(my_zero.to_slv(zsum) = x"3F800000", "zero 1.0 + 0.75ulp got "
            & to_string(my_zero.to_slv(zsum)));
        -- MULTIPLY (:876-982): 2**-100 * 2**-40 = 2**-140, below the smallest normal 2**-126;
        -- NORMALIZE with denormalize false returns zerofp (:425-433, :437-439) = 00000000.
        zprod := zp100 * zp40;
        check(my_zero.to_slv(zprod) = x"00000000", "zero 2**-100 * 2**-40 got "
            & to_string(my_zero.to_slv(zprod)));

        -- my_near: round_nearest, denormals, 3 guard bits.
        -- ADD: the guard bits are 110; CHECK_ROUND round_nearest (:194-207): the top bit is
        -- set and a further bit is set, so it rounds up: 1.0 + 1 ulp = 3F800001.
        nsum := none + nsmall;
        check(my_near.to_slv(nsum) = x"3F800001", "near 1.0 + 0.75ulp got "
            & to_string(my_near.to_slv(nsum)));
        -- MULTIPLY: NORMALIZE with denormalize true takes the denormal branch (:425-431,
        -- exp between -fraction_width-expon_base-1 and -expon_base-1), the exact product
        -- 2**-140 = 512 * 2**-149 has fraction field 000200 (sign 0, exponent 00): 00000200.
        nprod := np100 * np40;
        check(my_near.to_slv(nprod) = x"00000200", "near 2**-100 * 2**-40 got "
            & to_string(my_near.to_slv(nprod)));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== vhdl_floating_subtype_default_left_20261127 ====
-- IEEE 1076-2008 6.4.2.3, 6.5.2, 14.7.3.2: the implicit default value of a
-- signal of a scalar subtype T is T'LEFT. A floating type with its own range
-- (5.2.5.1) and a floating subtype start at the left bound of their range,
-- not at REAL'LEFT, whether the object is a signal, a record or array
-- element, a port, or an out port's driver, whose default value is the
-- driving value of the actual it alone drives.
-- Verified on Vivado xsim 2025.2.1 (same values).
package vfsdl_pkg is
  constant c : real := -2.5;
  type r is range -1.0 to 1.0;
  type rd is range 2.5 downto -3.0;
  subtype rs is real range c to 4.0;
  subtype rr is r range 0.5 downto -0.5;
  type rec is record
    x : r;
    y : integer;
    z : real;
    w : rs;
  end record;
  type arr is array (0 to 1) of r;
end package;

use work.vfsdl_pkg.all;
entity vfsdl_sub is
  generic (g : real := 3.25);
  port (
    pi  : in r;
    po  : out r;
    pg  : out real range g to 9.0;
    prs : out rs;
    pb  : out bit_vector(1 downto 0));
end entity;

architecture a of vfsdl_sub is
  signal sg : real range g downto -9.0;
begin
  process
  begin
    assert pi = -1.0 report "FAIL: pi=" & real'image(real(pi)) severity failure;
    assert sg = 1.5 report "FAIL: sg=" & real'image(sg) severity failure;
    wait;
  end process;
end architecture;

use work.vfsdl_pkg.all;
entity vhdl_floating_subtype_default_left_20261127 is
end entity;

architecture sim of vhdl_floating_subtype_default_left_20261127 is
  signal s : r;
  signal sd : rd;
  signal srs : rs;
  signal srr : rr;
  signal sr : rec;
  signal sa : arr;
  signal a2 : r;
  signal a3 : real := 5.0;
  signal a4 : rs := 3.0;
  signal a5 : bit_vector(1 downto 0) := "11";
begin
  u : entity work.vfsdl_sub
    generic map (g => 1.5)
    port map (pi => s, po => a2, pg => a3, prs => a4, pb => a5);

  check : process
  begin
    assert s = -1.0 report "FAIL: s=" & real'image(real(s)) severity failure;
    assert sd = 2.5 report "FAIL: sd=" & real'image(real(sd)) severity failure;
    assert srs = -2.5 report "FAIL: srs=" & real'image(srs) severity failure;
    assert srr = 0.5 report "FAIL: srr=" & real'image(real(srr)) severity failure;
    assert sr.x = -1.0 and sr.y = integer'left and sr.z = real'left
      and sr.w = -2.5
      report "FAIL: sr.x=" & real'image(real(sr.x)) & " sr.z="
        & real'image(sr.z) & " sr.w=" & real'image(sr.w)
      severity failure;
    assert sa(0) = -1.0 and sa(1) = -1.0
      report "FAIL: sa(1)=" & real'image(real(sa(1))) severity failure;
    -- Each actual is driven by its out port alone: its value is the port's
    -- default from initialization on.
    assert a2 = -1.0 report "FAIL: a2=" & real'image(real(a2)) severity failure;
    assert a3 = 1.5 report "FAIL: a3=" & real'image(a3) severity failure;
    assert a4 = -2.5 report "FAIL: a4=" & real'image(a4) severity failure;
    assert a5 = "00" report "FAIL: a5=" & to_string(a5) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_floating_subtype_variable_default_left_20261127 ====
-- IEEE 1076-2008 6.4.2.4, 6.4.2.3: the implicit default value of a variable
-- of a scalar subtype T is T'LEFT. A floating type with its own range
-- (5.2.5.1) and a floating subtype start at the left bound of their nearest
-- range, given by a literal or a constant, and so does each such element of
-- a record or array variable; REAL elements start at REAL'LEFT.
-- Verified on Vivado xsim 2025.2.1 (same values).
package vfsvdl_pkg is
  constant c : real := -2.5;
  type r is range -1.0 to 1.0;
  type rd is range 2.5 downto -3.0;
  subtype rs is real range c to 4.0;
  subtype rr is r range 0.5 downto -0.5;
  type rec is record
    x : r;
    y : integer;
    z : real;
    w : rs;
  end record;
  type arr is array (0 to 1) of r;
end package;

use work.vfsvdl_pkg.all;
entity vhdl_floating_subtype_variable_default_left_20261127 is
end entity;

architecture sim of vhdl_floating_subtype_variable_default_left_20261127 is
begin
  check : process
    variable v : r;
    variable vd : rd;
    variable vrs : rs;
    variable vrr : rr;
    variable vr : rec;
    variable va : arr;
  begin
    assert v = -1.0 report "FAIL: v=" & real'image(real(v)) severity failure;
    assert vd = 2.5 report "FAIL: vd=" & real'image(real(vd)) severity failure;
    assert vrs = -2.5 report "FAIL: vrs=" & real'image(vrs) severity failure;
    assert vrr = 0.5 report "FAIL: vrr=" & real'image(real(vrr)) severity failure;
    assert vr.x = -1.0 and vr.y = integer'left and vr.z = real'left
      and vr.w = -2.5
      report "FAIL: vr.x=" & real'image(real(vr.x)) & " vr.z="
        & real'image(vr.z) & " vr.w=" & real'image(vr.w)
      severity failure;
    assert va(0) = -1.0 and va(1) = -1.0
      report "FAIL: va(1)=" & real'image(real(va(1))) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_floating_type_constant_bounds ====
-- IEEE 1076-2008 5.2.3.1 and 5.2.5.1: a range constraint without units
-- defines a floating type when its bounds are of a floating type, whatever
-- the bounds are written as: here constants of type REAL declared in another
-- package. The type is a floating type (its values, attributes and
-- arithmetic are those of a floating type), as for a type whose bounds are
-- abstract literals. Values confirmed on Vivado xsim 2025.2.1.
package vhdl_floating_type_constant_bounds_pkg is
  constant lo : real := -1.5;
  constant hi : real := 2.5;
end package;

use work.vhdl_floating_type_constant_bounds_pkg.all;

entity vhdl_floating_type_constant_bounds is
end entity;

architecture sim of vhdl_floating_type_constant_bounds is
  type flt is range lo to hi;
  type lit is range -1.5 to 2.5;
  constant c : flt := 1.25;
  signal s : flt := 0.75;
begin
  process
    variable failures : natural := 0;
    variable l : lit := 1.25;
  begin
    if c * 2.0 /= 2.5 then failures := failures + 1; end if;
    if s + 0.5 /= flt'(1.25) then failures := failures + 1; end if;
    if flt'high /= 2.5 or flt'low /= -1.5 then failures := failures + 1; end if;
    if flt'image(c) /= lit'image(l) then failures := failures + 1; end if;
    if c / 2.0 /= 0.625 then failures := failures + 1; end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_folded_constant_runtime_index ====
-- IEEE 1076-2008 6.4.2.2, 8.4, 14.4.2.5: an architecture constant whose
-- value is a pure call folded when it is elaborated (`To_StdLogicVector(INIT)`
-- of a generic, as Xilinx simprim X_LUT4 declares INIT_reg) is read at an
-- index known only at run time (gate BE R5, b27 corpus regression
-- F-BE-R5-CONSTFOLD-INDEX). nvc 1.23.1 and Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_folded_constant_runtime_index is
  generic (INIT : bit_vector := X"00A5");
end entity;
architecture a of be_r5_vhdl_folded_constant_runtime_index is
  function slv_to_int(slv : std_logic_vector) return integer is
    variable n : integer := 0;
  begin
    for i in slv'high downto slv'low loop
      n := n * 2;
      if slv(i) = '1' then
        n := n + 1;
      end if;
    end loop;
    return n;
  end function;
  function int_to_slv4(n : natural) return std_logic_vector is
    variable r : std_logic_vector(3 downto 0);
    variable v : natural := n;
  begin
    for i in 0 to 3 loop
      if v mod 2 = 1 then
        r(i) := '1';
      else
        r(i) := '0';
      end if;
      v := v / 2;
    end loop;
    return r;
  end function;
  function flip(b : bit_vector) return bit_vector is
    variable r : bit_vector(b'range);
  begin
    for i in b'range loop
      r(i) := not b(i);
    end loop;
    return r;
  end function;
  constant init_reg : std_logic_vector(15 downto 0) := To_StdLogicVector(INIT);
  constant literal_reg : std_logic_vector(15 downto 0)
    := To_StdLogicVector(bit_vector'(X"3C00"));
  constant flipped : bit_vector(15 downto 0) := flip(INIT);
  signal sel : integer := 0;
begin
  process
    variable address : std_logic_vector(3 downto 0);
    variable ones : integer := 0;
  begin
    for k in 0 to 15 loop
      sel <= k;
      wait for 1 ns;
      address := int_to_slv4(k);
      -- INIT is 0 to 15: init_reg(15 downto 0) takes it by position.
      assert init_reg(sel) = To_StdULogic(INIT(15 - k))
        report "init_reg(" & integer'image(k) & ")" severity failure;
      assert init_reg(slv_to_int(address)) = init_reg(k)
        report "init_reg(slv_to_int)" severity failure;
      assert flipped(sel) = not INIT(15 - k)
        report "flipped(" & integer'image(k) & ")" severity failure;
      if literal_reg(sel) = '1' then
        ones := ones + 1;
      end if;
    end loop;
    assert ones = 4 report "literal_reg ones" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_folded_call_deferred_actual_check ====
--
-- A call whose value does not depend on its actual's value still checks
-- the actual against the formal's subtype (IEEE 1076-2008 4.2.2.2, 14.6),
-- but only when the call is evaluated: the right operand of AND / OR of
-- BOOLEAN values is evaluated only when the left one does not decide the
-- result (9.2.2). Here k = -1 lies outside NATURAL, and every call of fc
-- with k is one the operators do not evaluate.
entity bf_vhdl_folded_call_deferred_actual_check is
end entity;

architecture sim of bf_vhdl_folded_call_deferred_actual_check is
  function fc(x : natural) return integer is
  begin
    return 3;
  end function;

  function fr(x : integer range 2 to 9) return integer is
  begin
    return 7;
  end function;
begin
  process
    variable n : integer := 5;
    variable k : integer := -1;
    variable b : boolean := false;
    variable t : boolean := true;
    variable acc : integer := 0;
  begin
    for i in 0 to 9 loop
      n := i;
      acc := acc + fc(n) + fc(n + 1);
    end loop;
    assert acc = 60 report "fc sum " & integer'image(acc) severity failure;
    for i in 2 to 9 loop
      n := i;
      acc := acc + fr(n);
    end loop;
    assert acc = 116 report "fr sum " & integer'image(acc) severity failure;
    if b and fc(k) = 3 then
      acc := 0;
    end if;
    if t or fc(k) = 3 then
      acc := acc + 1;
    end if;
    if (b and fc(k) > 0) or (t or fr(k) = 7) then
      acc := acc + 1;
    end if;
    assert acc = 118 report "acc " & integer'image(acc) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_force_out_driven_signal ====
-- `force out` forces the driving value of the signal, whatever its drivers are, the forcing
-- process's own among them, until the release (IEEE 1076-2008 10.5.2.1, 14.7.3.2). 'DRIVING_VALUE
-- stays the value of the process's driver (16.2.4).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_force_out_driven_signal is
end entity;

architecture test of bf_vhdl_force_out_driven_signal is
  signal wire_s : std_logic;
  signal bus_s : std_logic_vector(3 downto 0);
begin
  other_driver : process
  begin
    wire_s <= '0';
    bus_s <= "0011";
    wait for 5 ns;
    bus_s <= "0101";
    wait;
  end process;

  forcing : process
  begin
    wire_s <= 'Z';
    bus_s <= "ZZZZ";
    wait for 2 ns;
    wire_s <= force out '1';
    bus_s(2 downto 1) <= force out "10";
    wait for 1 ns;
    assert wire_s = '1' report "forced bit " & to_string(wire_s) severity failure;
    assert wire_s'driving_value = 'Z' report "own driver" severity failure;
    assert bus_s = "0101" report "forced part " & to_string(bus_s) severity failure;
    wire_s <= '1';
    wait for 3 ns;
    assert wire_s = '1' report "forced over 0 and 1 " & to_string(wire_s) severity failure;
    assert bus_s = "0101" report "new driver value " & to_string(bus_s) severity failure;
    wire_s <= release out;
    bus_s(2) <= release out;
    wait for 1 ns;
    assert wire_s = 'X' report "released bit " & to_string(wire_s) severity failure;
    bus_s(1) <= release out;
    wait for 1 ns;
    assert bus_s = "0101" report "released part " & to_string(bus_s) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_force_resolved_signals ====
-- A force or release involves no driver (IEEE 1076-2019 10.5.2.1 NOTE 1), so
-- a process that only forces a resolved signal is no source of it: the signal
-- keeps the value its drivers resolve to before the force, beside a forced
-- element, and after the release (14.7.3.2, 14.7.3.3).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_force_resolved_leaf is
  port (q : out std_logic_vector(3 downto 0));
end entity;

architecture a of bf_vhdl_force_resolved_leaf is
  signal s : std_logic_vector(3 downto 0);
begin
  s <= "0011";
  q <= s;
  -- The default mode of an OUT port's force is OUT (10.5.2.1).
  process
  begin
    wait for 12 ns;
    q <= force "1100";
    wait for 2 ns;
    q <= release;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_force_resolved_signals is
end entity;

architecture a of bf_vhdl_force_resolved_signals is
  type int_vector is array (natural range <>) of integer;
  function total(v : int_vector) return integer is
    variable s : integer := 0;
  begin
    for i in v'range loop
      s := s + v(i);
    end loop;
    return s;
  end function;
  signal w : std_logic_vector(3 downto 0);
  signal b : std_logic;
  signal two : std_logic_vector(3 downto 0);
  signal undriven : std_logic_vector(3 downto 0) := "0110";
  signal o : std_logic;
  signal n : total integer := 1;
  signal q : std_logic_vector(3 downto 0);
begin
  w <= "1001", "0110" after 4 ns;
  b <= '1';
  two <= "01ZZ";
  two <= "ZZ10";
  o <= '0';
  n <= 3;
  n <= 4;
  u : entity work.bf_vhdl_force_resolved_leaf port map (q => q);

  forcing : process
  begin
    wait for 1 ns;
    w <= force "1100";
    b <= force '0';
    two(3) <= force '1';
    undriven <= force "1111";
    n <= force 9;
    wait for 1 ns;
    assert w = "1100" and b = '0' and two = "1110" and undriven = "1111"
        and n = 9
      report "forced " & to_string(w) & to_string(b) & to_string(two)
        & to_string(undriven) & integer'image(n) severity failure;
    w <= release;
    b <= release;
    two <= release;
    undriven <= release;
    n <= release;
    wait for 1 ns;
    assert w = "1001" and b = '1' and two = "0110" and undriven = "0110"
        and n = 7
      report "released " & to_string(w) & to_string(b) & to_string(two)
        & to_string(undriven) & integer'image(n) severity failure;
    -- The driver changes while two elements are forced.
    w(1 downto 0) <= force "11";
    wait for 500 ps;
    assert w = "1011" report "part " & to_string(w) severity failure;
    wait for 1 ns;
    assert w = "0111" report "part, changed " & to_string(w) severity failure;
    w(0) <= release;
    wait for 500 ps;
    assert w = "0110" report "one released " & to_string(w) severity failure;
    w(1) <= release;
    wait for 1 ns;
    assert w = "0110" report "both released " & to_string(w) severity failure;
    -- A driving-value force, with an effective-value force over it.
    o <= force out '1';
    undriven <= force out "0001";
    n <= force out 8;
    wait for 1 ns;
    assert o = '1' and undriven = "0001" and n = 8
      report "out " & to_string(o) & to_string(undriven)
        & integer'image(n) severity failure;
    o <= force in 'L';
    wait for 1 ns;
    assert o = 'L' report "in " & to_string(o) severity failure;
    o <= release in;
    wait for 1 ns;
    assert o = '1' report "in released " & to_string(o) severity failure;
    undriven <= release out;
    n <= release out;
    wait for 1 ns;
    assert o = '1' and undriven = "0110" and n = 7
      report "out released " & to_string(undriven) & integer'image(n)
      severity failure;
    wait;
  end process;

  -- Another process releases the driving value.
  releasing : process
  begin
    wait for 11 ns;
    o <= release out;
    wait for 500 ps;
    assert o = '0' report "o " & to_string(o) severity failure;
    assert q = "0011" report "q " & to_string(q) severity failure;
    wait for 1 ns;
    assert q = "1100" report "q forced " & to_string(q) severity failure;
    wait for 2 ns;
    assert q = "0011" report "q released " & to_string(q) severity failure;
    report "PASS";
    wait;
  end process;

  -- A process that forces nothing reads the resolved values.
  reading : process
  begin
    wait for 500 ps;
    assert w = "1001" and b = '1' and two = "0110" and o = '0' and n = 7
      report "before " & to_string(w) & to_string(b) & to_string(two)
        & to_string(o) & integer'image(n) severity failure;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_forced_wide_ports ====
-- Output ports of 64, 128 and 256 bits that drive elements of an inout record, two
-- of them forced and released through external names (IEEE 1076-2008 8.7, 10.5.2,
-- 14.7.3): the actual takes the port's whole driving value.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
package bf_vhdl_forced_wide_ports_pkg is
  type bus_t is record
    d : std_logic_vector; k : std_logic_vector; v : std_logic;
  end record;
end;
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_forced_wide_ports_dut is
  generic (w : positive);
  port (clk : in std_logic; d : out std_logic_vector(w - 1 downto 0);
    k : out std_logic_vector(w / 8 - 1 downto 0); v : out std_logic);
end;
architecture a of bf_vhdl_forced_wide_ports_dut is
begin
  d <= (others => clk);
  k <= (others => not clk);
  v <= clk;
end;
library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_forced_wide_ports_pkg.all;
entity bf_vhdl_forced_wide_ports_th is
  generic (w : positive);
  port (clk : in std_logic; b : inout bus_t(d(w - 1 downto 0), k(w / 8 - 1 downto 0)));
end;
architecture a of bf_vhdl_forced_wide_ports_th is
begin
  i : entity work.bf_vhdl_forced_wide_ports_dut generic map (w) port map (clk, b.d, b.k, b.v);
end;
library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_forced_wide_ports_pkg.all;
entity bf_vhdl_forced_wide_ports is end;
architecture t of bf_vhdl_forced_wide_ports is
  signal clk : std_logic := '0';
  signal force_d : std_logic := '0';
  signal b1 : bus_t(d(127 downto 0), k(15 downto 0));
  signal b2 : bus_t(d(63 downto 0), k(7 downto 0));
  signal b3 : bus_t(d(255 downto 0), k(31 downto 0));
begin
  u1 : entity work.bf_vhdl_forced_wide_ports_th generic map (128) port map (clk, b1);
  u2 : entity work.bf_vhdl_forced_wide_ports_th generic map (64) port map (clk, b2);
  u3 : entity work.bf_vhdl_forced_wide_ports_th generic map (256) port map (clk, b3);
  b1.d <= (others => 'Z');
  b1.k <= (others => 'Z');
  b1.v <= 'Z';
  b3.d <= (others => 'Z');
  process (force_d)
    alias d1 is << signal .bf_vhdl_forced_wide_ports.u1.i.d : std_logic_vector(127 downto 0) >>;
    alias d3 is << signal .bf_vhdl_forced_wide_ports.u3.i.d : std_logic_vector(255 downto 0) >>;
  begin
    if force_d = '1' then
      d1 <= force out not d1;
      d3 <= force out not d3;
    elsif falling_edge(force_d) then
      d1 <= release out;
      d3 <= release out;
    end if;
  end process;
  process
    constant ones : std_logic_vector(255 downto 0) := (others => '1');
    constant zeros : std_logic_vector(255 downto 0) := (others => '0');
  begin
    for i in 1 to 3 loop
      wait for 1 ns;
      assert b1.d = zeros(127 downto 0) and b1.k = ones(15 downto 0) and b1.v = '0' report "b1 low" severity error;
      assert b2.d = zeros(63 downto 0) and b2.k = ones(7 downto 0) and b2.v = '0' report "b2 low" severity error;
      assert b3.d = zeros and b3.k = ones(31 downto 0) and b3.v = '0' report "b3 low" severity error;
      clk <= '1';
      wait for 1 ns;
      assert b1.d = ones(127 downto 0) and b1.k = zeros(15 downto 0) and b1.v = '1' report "b1 high" severity error;
      assert b2.d = ones(63 downto 0) and b2.k = zeros(7 downto 0) and b2.v = '1' report "b2 high" severity error;
      assert b3.d = ones and b3.k = zeros(31 downto 0) and b3.v = '1' report "b3 high" severity error;
      clk <= '0';
    end loop;
    wait for 1 ns;
    force_d <= '1';
    wait for 1 ns;
    assert b1.d = ones(127 downto 0) and b1.k = ones(15 downto 0) report "b1 forced" severity error;
    assert b3.d = ones report "b3 forced" severity error;
    force_d <= '0';
    wait for 1 ns;
    assert b1.d = zeros(127 downto 0) and b1.v = '0' report "b1 released" severity error;
    assert b3.d = zeros report "b3 released" severity error;
    report "PASS";
    wait;
  end process;
end;


-- ==== be_r5_vhdl_formal_conversion_constant_result ====
-- IEEE 1076-2008 6.5.7.1, 14.7.3.3: a formal conversion `f(s)` converts the
-- value of the port s, and an actual part conversion `g(d)` of an inout port
-- converts the value of d, whether or not the function's result depends on
-- its argument. Here every conversion function returns a constant (an
-- architecture constant or a literal), so each converted signal takes that
-- value; the converted object is the conversion's source all the same (gate
-- BE R5: such a conversion was rejected, FSIM-ELAB-VHCOMP-009, as in VESTs
-- tc406-tc481 and nvc vests11). Vivado xsim 2025.2.1 and nvc 1.23.1 print
-- PASS.
entity be_r5_fccr_model is
  port (
    f1 : out integer := 3;
    f2 : inout integer := 3;
    f3 : in integer
  );
end entity;

architecture rtl of be_r5_fccr_model is
begin
  process
  begin
    wait for 1 ns;
    assert f3 = 3 report "FAIL f3 " & integer'image(f3) severity failure;
    assert f2 = 3 report "FAIL f2 " & integer'image(f2) severity failure;
    wait;
  end process;
end architecture;

entity be_r5_vhdl_formal_conversion_constant_result is
end entity;

architecture sim of be_r5_vhdl_formal_conversion_constant_result is
  constant c1 : boolean := true;
  function complex_scalar(s : boolean) return integer is
  begin
    return 3;
  end function;
  function scalar_complex(s : integer) return boolean is
  begin
    return c1;
  end function;
  component cmodel is
    port (
      f1 : out integer;
      f2 : inout integer;
      f3 : in integer
    );
  end component;
  for u1 : cmodel use entity work.be_r5_fccr_model(rtl);
  signal s1, s2, e1 : boolean;
  signal s3 : boolean := c1;
begin
  u1 : cmodel
    port map (
      scalar_complex(f1) => s1,
      scalar_complex(f2) => complex_scalar(s2),
      f3 => complex_scalar(s3)
    );
  u2 : entity work.be_r5_fccr_model(rtl)
    port map (
      scalar_complex(f1) => e1,
      f2 => open,
      f3 => 3
    );

  check : process
  begin
    wait for 2 ns;
    assert s1 = c1 and s2 = c1 and e1 = c1
      report "FAIL " & boolean'image(s1) & " " & boolean'image(s2) & " "
        & boolean'image(e1) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k2_formal_package_types ====
-- IEEE 1076-2019 6.5.5, 6.5.7.2, 4.9: in an instance of a generic package
-- whose formal generic package is associated with an actual instance, a
-- type, subtype or constant of the formal package denotes the actual
-- instance's copy of it. Calls of the instance's subprograms therefore take
-- and return the actual's types: with a design-unit actual, with a local
-- actual, and in IEEE.FLOAT_PKG (whose formal FIXED_PKG is IEEE.FIXED_PKG,
-- G.4).
package k2_fp_base is
    generic (n : integer);
    type level is range 0 to 100;
    constant base : level := level(n);
    function bump (x : level) return level;
end package;

package body k2_fp_base is
    function bump (x : level) return level is
    begin
        return x + base;
    end function;
end package body;

package k2_fp_user is
    generic (package fp is new work.k2_fp_base generic map (<>));
    use fp.all;
    function make (x : integer) return level;
    function twice (x : level) return level;
end package;

package body k2_fp_user is
    function make (x : integer) return level is
    begin
        return level(x) + base;
    end function;

    function twice (x : level) return level is
    begin
        return bump(bump(x));
    end function;
end package body;

package k2_fp_actual is new work.k2_fp_base generic map (n => 3);
package k2_fp_instance is new work.k2_fp_user generic map (fp => work.k2_fp_actual);

library ieee;
use ieee.float_pkg.all;
use ieee.fixed_pkg.all;
-- The predefined "=" of each LEVEL is declared in its package (5.2.6):
-- visible here through a use clause (12.4). The two LEVEL types are
-- homographs, so neither is directly visible; they are named by expanded
-- names.
use work.k2_fp_actual.all;

entity k2_formal_package_types is
end entity;

architecture a of k2_formal_package_types is
    package local_actual is new work.k2_fp_base generic map (n => 5);
    use local_actual.all;
    package local_instance is new work.k2_fp_user generic map (fp => local_actual);
begin
    process is
        variable unit_level : work.k2_fp_actual.level;
        variable local_level : local_actual.level;
        subtype ufixed7 is ufixed (3 downto -3);
        variable f : float32;
        variable u : ufixed7;
    begin
        unit_level := work.k2_fp_instance.make(1);
        assert unit_level = 4 report "design-unit actual: make" severity failure;
        unit_level := work.k2_fp_instance.twice(unit_level);
        assert unit_level = 10 report "design-unit actual: twice" severity failure;
        local_level := local_instance.make(1);
        assert local_level = 6 report "local actual: make" severity failure;
        local_level := local_instance.twice(local_level);
        assert local_level = 16 report "local actual: twice" severity failure;
        f := to_float(2.5);
        u := to_ufixed(f, u'high, u'low);
        assert to_real(u) = 2.5 report "float_pkg: to_ufixed" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_formal_element_constraints ====
-- IEEE 1076-2008 4.2.2.2 and 5.3.2.2: an unbounded array formal takes its
-- index ranges and element constraints from its actual; 8.4: indexed names
-- of record elements of array elements; 5.3.2.1: a table indexed by
-- STD_ULOGIC with character literal indices.
library ieee;
use ieee.std_logic_1164.all;

entity formal_element_constraints is
end entity;

architecture sim of formal_element_constraints is
  type int_array is array (integer range <>) of integer_vector;
  type rec is record
    x : integer_vector;
  end record;
  type rec_vec is array (natural range <>) of rec;
  type u_table is array (std_ulogic) of integer;
  constant weights : u_table := ('U' => 9, '0' => 0, '1' => 1, others => 5);

  function total(x : int_array) return integer is
    variable t : integer := 0;
  begin
    for i in x'range loop
      for j in x(i)'range loop
        t := t + x(i)(j);
      end loop;
    end loop;
    return t;
  end function;

  signal s1 : int_array(1 to 3)(1 to 2) := ((1, 2), (3, 4), (5, 6));
  signal t : rec_vec(1 to 2)(x(1 to 3));
begin
  process
    variable failures : natural := 0;
  begin
    if total(s1) /= 21 or s1(2)'length /= 2 then
      failures := failures + 1;
    end if;
    t(1).x(2) <= 7;
    t(2).x <= (1, 2, 3);
    wait for 1 ns;
    if t(1).x(2) /= 7 or t(2).x(3) /= 3 then
      failures := failures + 1;
    end if;
    if weights('U') /= 9 or weights('1') /= 1 or weights('Z') /= 5 then
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_forwarded_string_formal_bounds ====
-- IEEE 1076-2008 4.2.2.2, 6.4.2.2: an unconstrained STRING formal has its
-- actual's index range, and passed on to another subprogram it gives that
-- range to the next formal: a function result with the range of its
-- returned value (9 downto 7 here, not 1 to 3), a variable, a qualified
-- expression, through one and two levels of calls (KF-1217-11).
entity bf_vhdl_forwarded_string_formal_bounds is
end entity;

architecture sim of bf_vhdl_forwarded_string_formal_bounds is
  function bounds(s : string) return string is
  begin
    return integer'image(s'left) & " " & integer'image(s'right) & " " & s;
  end function;
  function f_id(s : string) return string is
  begin
    return s;
  end function;
  function fwd(s : string) return string is
  begin
    return bounds(s);
  end function;
  function fwd2(s : string) return string is
  begin
    return fwd(s);
  end function;
  procedure check(variable got : out boolean; s : string; expected : string) is
  begin
    got := bounds(s) = expected;
  end procedure;
begin
  process
    variable d : string(9 downto 7) := "xyz";
    variable ok : boolean;
  begin
    assert fwd(f_id(d)) = "9 7 xyz" report "fwd(f_id) " & fwd(f_id(d)) severity failure;
    assert fwd2(f_id(d)) = "9 7 xyz" report "fwd2(f_id) " & fwd2(f_id(d)) severity failure;
    assert fwd(d) = "9 7 xyz" report "fwd(d) " & fwd(d) severity failure;
    assert fwd(string'(d)) = "9 7 xyz" report "fwd(qualified) " & fwd(string'(d)) severity failure;
    check(ok, f_id(d), "9 7 xyz");
    assert ok report "procedure forwarding" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
