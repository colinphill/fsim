-- fsim: top=e2_audit_float_15(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): subprograms the
-- package body defines and a user can call with run-time (non-static) operands
-- or in other forms: abs, sqrt, finite, isnan, unordered, is_negative,
-- to_integer, to_slv, the size_res forms of the constants, to_float from
-- STD_ULOGIC_VECTOR/UNSIGNED/SIGNED. The e1b2 lowering reports an elaboration
-- error for each (FSIM-ELAB-VHFLT-001/003, FSIM-ELAB-082); the expected values
-- come from float_generic_pkg-body.vhdl (":<line>").
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_15 is
end entity e2_audit_float_15;

architecture t of e2_audit_float_15 is
begin
  process
    variable ok : boolean := true;
    variable x, y, z, m : float32;
    variable r  : real;
    variable i  : integer;
    variable bl : boolean;
    variable u  : std_ulogic;
    variable b  : std_ulogic_vector(31 downto 0);
    variable bs : std_logic_vector(31 downto 0);
  begin
    -- ==== abs :691-705 (clears the sign bit; to_01(arg,'X') first) ====
    -- abs -3.0
    -- sign bit forced to '0' (:699-700)
    x := x"C0400000";
    z := abs(x);
    b := std_ulogic_vector(z);
    assert b = x"40400000" report "float15: abs -3.0 got " & to_hstring(b) severity error;
    ok := ok and b = x"40400000";
    -- abs -0
    -- sign bit forced to '0' (:699-700)
    x := x"80000000";
    z := abs(x);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float15: abs -0 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- abs -NaN
    -- sign bit forced to '0' (:699-700)
    x := x"FFC00000";
    z := abs(x);
    b := std_ulogic_vector(z);
    assert b = x"7FC00000" report "float15: abs -NaN got " & to_hstring(b) severity error;
    ok := ok and b = x"7FC00000";
    -- abs -inf
    -- sign bit forced to '0' (:699-700)
    x := x"FF800000";
    z := abs(x);
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float15: abs -inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- abs 3.0
    -- sign bit forced to '0' (:699-700)
    x := x"40400000";
    z := abs(x);
    b := std_ulogic_vector(z);
    assert b = x"40400000" report "float15: abs 3.0 got " & to_hstring(b) severity error;
    ok := ok and b = x"40400000";
    -- ==== sqrt :1752-1823 with a run-time operand ====
    -- sqrt var 4.0
    -- perfect square -> 2.0
    x := x"40800000";
    z := sqrt(x);
    b := std_ulogic_vector(z);
    assert b = x"40000000" report "float15: sqrt var 4.0 got " & to_hstring(b) severity error;
    ok := ok and b = x"40000000";
    -- sqrt var -4.0
    -- neg_normal -> qnanfp (:1775-1780)
    x := x"C0800000";
    z := sqrt(x);
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float15: sqrt var -4.0 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- sqrt var +0
    -- pos_zero -> zerofp (:1784-1786)
    x := x"00000000";
    z := sqrt(x);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float15: sqrt var +0 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- sqrt var -0
    -- neg_zero -> neg_zerofp (:1787-1789)
    x := x"80000000";
    z := sqrt(x);
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float15: sqrt var -0 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- sqrt var +inf
    -- pos_inf -> pos_inffp (:1781-1783)
    x := x"7F800000";
    z := sqrt(x);
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float15: sqrt var +inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- sqrt var NaN
    -- nan -> qnanfp (:1775-1780)
    x := x"7FC00000";
    z := sqrt(x);
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float15: sqrt var NaN got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- ==== finite :4905-4916 / isnan :4919-4932 / unordered :4888-4902 / is_negative :1825-1829, run-time operands ====
    -- finite var 3.0
    -- pos_normal -> false
    x := x"40400000";
    bl := finite(x);
    assert bl = false report "float15: finite var 3.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- finite var +inf
    -- pos_inf -> true
    x := x"7F800000";
    bl := finite(x);
    assert bl = true report "float15: finite var +inf got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- finite var -inf
    -- neg_inf -> true
    x := x"FF800000";
    bl := finite(x);
    assert bl = true report "float15: finite var -inf got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- finite var NaN
    -- nan -> false
    x := x"7FC00000";
    bl := finite(x);
    assert bl = false report "float15: finite var NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- isnan var NaN
    -- nan -> true
    x := x"7FC00000";
    bl := isnan(x);
    assert bl = true report "float15: isnan var NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- isnan var qNaN
    -- quiet_nan -> true
    x := x"7F800001";
    bl := isnan(x);
    assert bl = true report "float15: isnan var qNaN got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- isnan var 3.0
    -- normal -> false
    x := x"40400000";
    bl := isnan(x);
    assert bl = false report "float15: isnan var 3.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- unordered var NaN,1
    -- nan operand
    x := x"7FC00000";
    y := x"3F800000";
    bl := unordered(x, y);
    assert bl = true report "float15: unordered var NaN,1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- unordered var 1,2
    -- ordered
    x := x"3F800000";
    y := x"40000000";
    bl := unordered(x, y);
    assert bl = false report "float15: unordered var 1,2 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- unordered var inf,1
    -- infinity is ordered
    x := x"7F800000";
    y := x"3F800000";
    bl := unordered(x, y);
    assert bl = false report "float15: unordered var inf,1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- is_negative var -0
    -- sign bit set
    x := x"80000000";
    bl := is_negative(x);
    assert bl = true report "float15: is_negative var -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- is_negative var +0
    -- sign bit clear
    x := x"00000000";
    bl := is_negative(x);
    assert bl = false report "float15: is_negative var +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- is_negative var -3
    -- sign bit set
    x := x"C0400000";
    bl := is_negative(x);
    assert bl = true report "float15: is_negative var -3 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- ==== to_integer :3155-3226 with a run-time operand ====
    -- to_integer var 5.0
    -- 5
    x := x"40A00000";
    i := to_integer(x);
    assert i = 5 report "float15: to_integer var 5.0 got " & integer'image(i) severity error;
    ok := ok and i = 5;
    -- to_integer var 2.5
    -- tie to even
    x := x"40200000";
    i := to_integer(x);
    assert i = 2 report "float15: to_integer var 2.5 got " & integer'image(i) severity error;
    ok := ok and i = 2;
    -- to_integer var 3.5
    -- tie to even
    x := x"40600000";
    i := to_integer(x);
    assert i = 4 report "float15: to_integer var 3.5 got " & integer'image(i) severity error;
    ok := ok and i = 4;
    -- to_integer var 0.5
    -- 0.5 -> 0
    x := x"3F000000";
    i := to_integer(x);
    assert i = 0 report "float15: to_integer var 0.5 got " & integer'image(i) severity error;
    ok := ok and i = 0;
    -- to_integer var 0.75
    -- 0.75 -> 1
    x := x"3F400000";
    i := to_integer(x);
    assert i = 1 report "float15: to_integer var 0.75 got " & integer'image(i) severity error;
    ok := ok and i = 1;
    -- to_integer var -2.5
    -- -2
    x := x"C0200000";
    i := to_integer(x);
    assert i = -2 report "float15: to_integer var -2.5 got " & integer'image(i) severity error;
    ok := ok and i = -2;
    -- to_integer var NaN
    -- nan -> 0 (:3172-3173)
    x := x"7FC00000";
    i := to_integer(x);
    assert i = 0 report "float15: to_integer var NaN got " & integer'image(i) severity error;
    ok := ok and i = 0;
    -- to_integer var +inf
    -- pos_inf -> INTEGER'high (:3174-3175)
    x := x"7F800000";
    i := to_integer(x);
    assert i = 2147483647 report "float15: to_integer var +inf got " & integer'image(i) severity error;
    ok := ok and i = 2147483647;
    -- to_integer var -inf
    -- neg_inf -> INTEGER'low (:3176-3177)
    x := x"FF800000";
    i := to_integer(x);
    assert i = -2147483648 report "float15: to_integer var -inf got " & integer'image(i) severity error;
    ok := ok and i = -2147483648;
    -- to_integer var mind
    -- denormal -> 0 (:3172-3173)
    x := x"00000001";
    i := to_integer(x);
    assert i = 0 report "float15: to_integer var mind got " & integer'image(i) severity error;
    ok := ok and i = 0;
    -- ==== to_slv :404-407 with a run-time operand ====
    -- to_slv var 1.0
    -- bits of the operand
    x := x"3F800000";
    bs := to_slv(x);
    assert bs = x"3F800000" report "float15: to_slv var 1.0 got " & to_hstring(bs) severity error;
    ok := ok and bs = x"3F800000";
    -- to_slv var -0
    -- bits of the operand
    x := x"80000000";
    bs := to_slv(x);
    assert bs = x"80000000" report "float15: to_slv var -0 got " & to_hstring(bs) severity error;
    ok := ok and bs = x"80000000";
    -- to_slv var NaN
    -- bits of the operand
    x := x"7FC00000";
    bs := to_slv(x);
    assert bs = x"7FC00000" report "float15: to_slv var NaN got " & to_hstring(bs) severity error;
    ok := ok and bs = x"7FC00000";
    -- ==== size_res forms of the constants :5015-5069 (sized by the argument) ====
    -- zerofp(x)
    -- size_res form returns the sized constant (:5015-5022)
    x := x"40400000";
    z := zerofp(x);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float15: zerofp(x) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- neg_zerofp(x)
    -- size_res form returns the sized constant (:5060-5067)
    x := x"40400000";
    z := neg_zerofp(x);
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float15: neg_zerofp(x) got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- pos_inffp(x)
    -- size_res form returns the sized constant (:5042-5049)
    x := x"40400000";
    z := pos_inffp(x);
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float15: pos_inffp(x) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- neg_inffp(x)
    -- size_res form returns the sized constant (:5051-5058)
    x := x"40400000";
    z := neg_inffp(x);
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float15: neg_inffp(x) got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- nanfp(x)
    -- size_res form returns the sized constant (:5024-5031)
    x := x"40400000";
    z := nanfp(x);
    b := std_ulogic_vector(z);
    assert b = x"7FC00000" report "float15: nanfp(x) got " & to_hstring(b) severity error;
    ok := ok and b = x"7FC00000";
    -- qnanfp(x)
    -- size_res form returns the sized constant (:5033-5040)
    x := x"40400000";
    z := qnanfp(x);
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float15: qnanfp(x) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- ==== to_float from vectors :2862-2876 (STD_ULOGIC_VECTOR: bits reinterpreted) and :2759-2857 (UNSIGNED/SIGNED: integer value) ====
    -- to_float(sulv)
    -- bits reinterpreted: 3F800000
    b := x"3F800000";
    z := to_float(b, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"3F800000" report "float15: to_float(sulv) got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800000";
    -- to_float(unsigned 5)
    -- value 5 -> 40A00000
    z := to_float(ieee.numeric_std.to_unsigned(5, 32), 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"40A00000" report "float15: to_float(unsigned 5) got " & to_hstring(b) severity error;
    ok := ok and b = x"40A00000";
    -- to_float(signed -5)
    -- value -5 -> C0A00000
    z := to_float(ieee.numeric_std.to_signed(-5, 32), 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"C0A00000" report "float15: to_float(signed -5) got " & to_hstring(b) severity error;
    ok := ok and b = x"C0A00000";
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
