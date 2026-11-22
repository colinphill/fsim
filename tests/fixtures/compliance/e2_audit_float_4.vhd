-- fsim: top=e2_audit_float_4(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
