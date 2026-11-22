-- fsim: top=e2_audit_float_13(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- natives that fsim lowers only for locally static operands (calls built from
-- to_float(INTEGER, 8, 23), zerofp/neg_zerofp/nanfp/qnanfp/pos_inffp/neg_inffp(8, 23),
-- add/subtract/multiply/divide): sqrt :1752, finite :4905, isnan :4919,
-- unordered :4888, is_negative :1825, to_slv :404, to_integer :3155 and the
-- named add/subtract/multiply/divide with special operands, against the package
-- body (float_generic_pkg-body.vhdl, ":<line>").
-- (part 1 of 2)
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_13 is
end entity e2_audit_float_13;

architecture t of e2_audit_float_13 is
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
    -- ==== sqrt :1752-1823 (class cases :1773-1789; qnanfp for NaN and negative operands) ====
    -- sqrt(to_float(4, 8, 23))
    -- Newton iteration on 1.0*2**2 converges to 1.0 (+exponent 1) -> 2.0
    z := sqrt(to_float(4, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"40000000" report "float13: sqrt(to_float(4, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"40000000";
    -- sqrt(to_float(9, 8, 23))
    -- 9 = 2.25*2**2 odd exponent -> sqrt(2.25)=1.5 -> 3.0
    z := sqrt(to_float(9, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"40400000" report "float13: sqrt(to_float(9, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"40400000";
    -- sqrt(to_float(1, 8, 23))
    -- Newton fixed point 1.0
    z := sqrt(to_float(1, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"3F800000" report "float13: sqrt(to_float(1, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800000";
    -- sqrt(to_float(16, 8, 23))
    -- 4.0
    z := sqrt(to_float(16, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"40800000" report "float13: sqrt(to_float(16, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"40800000";
    -- sqrt(divide(to_float(1, 8, 23), to_float(4, 8, 23)))
    -- sqrt(0.25) = 0.5
    z := sqrt(divide(to_float(1, 8, 23), to_float(4, 8, 23)));
    b := std_ulogic_vector(z);
    assert b = x"3F000000" report "float13: sqrt(divide(to_float(1, 8, 23), to_float(4, 8, 23))) got " & to_hstring(b) severity error;
    ok := ok and b = x"3F000000";
    -- sqrt(zerofp(8, 23))
    -- pos_zero -> zerofp (:1784-1786)
    z := sqrt(zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float13: sqrt(zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- sqrt(neg_zerofp(8, 23))
    -- neg_zero -> neg_zerofp (:1787-1789)
    z := sqrt(neg_zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float13: sqrt(neg_zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- sqrt(pos_inffp(8, 23))
    -- pos_inf -> pos_inffp (:1781-1783)
    z := sqrt(pos_inffp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float13: sqrt(pos_inffp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- sqrt(neg_inffp(8, 23))
    -- neg_inf -> qnanfp (:1775-1780)
    z := sqrt(neg_inffp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: sqrt(neg_inffp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- sqrt(nanfp(8, 23))
    -- nan -> qnanfp
    z := sqrt(nanfp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: sqrt(nanfp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- sqrt(qnanfp(8, 23))
    -- quiet_nan -> qnanfp
    z := sqrt(qnanfp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: sqrt(qnanfp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- sqrt(to_float(-4, 8, 23))
    -- neg_normal -> qnanfp (:1775-1780)
    z := sqrt(to_float(-4, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: sqrt(to_float(-4, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- ==== named add/subtract/multiply/divide with static operands (same body as the operators) ====
    -- add(pos_inffp(8, 23), neg_inffp(8, 23))
    -- inf + -inf -> qnanfp (:757-763)
    z := add(pos_inffp(8, 23), neg_inffp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: add(pos_inffp(8, 23), neg_inffp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- add(pos_inffp(8, 23), to_float(1, 8, 23))
    -- inf + x -> pos_inffp
    z := add(pos_inffp(8, 23), to_float(1, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float13: add(pos_inffp(8, 23), to_float(1, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- add(neg_zerofp(8, 23), neg_zerofp(8, 23))
    -- -0 + -0 -> -0 (:770-772)
    z := add(neg_zerofp(8, 23), neg_zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float13: add(neg_zerofp(8, 23), neg_zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- add(zerofp(8, 23), neg_zerofp(8, 23))
    -- +0 + -0 -> +0 (:857)
    z := add(zerofp(8, 23), neg_zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float13: add(zerofp(8, 23), neg_zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- add(nanfp(8, 23), to_float(1, 8, 23))
    -- nan operand -> qnanfp (:757-763)
    z := add(nanfp(8, 23), to_float(1, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: add(nanfp(8, 23), to_float(1, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- add(to_float(16777216, 8, 23), to_float(1, 8, 23))
    -- 2**24 + 1: tie, fract_in 0 -> even
    z := add(to_float(16777216, 8, 23), to_float(1, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"4B800000" report "float13: add(to_float(16777216, 8, 23), to_float(1, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800000";
    -- add(to_float(16777216, 8, 23), to_float(3, 8, 23))
    -- 2**24 + 3: tie, fract_in 1 -> up (2**24+4)
    z := add(to_float(16777216, 8, 23), to_float(3, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"4B800002" report "float13: add(to_float(16777216, 8, 23), to_float(3, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800002";
    -- subtract(to_float(5, 8, 23), to_float(3, 8, 23))
    -- 2.0
    z := subtract(to_float(5, 8, 23), to_float(3, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"40000000" report "float13: subtract(to_float(5, 8, 23), to_float(3, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"40000000";
    -- subtract(zerofp(8, 23), zerofp(8, 23))
    -- add(+0, -0) -> +0
    z := subtract(zerofp(8, 23), zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float13: subtract(zerofp(8, 23), zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- subtract(pos_inffp(8, 23), pos_inffp(8, 23))
    -- add(inf, -inf) -> qnanfp
    z := subtract(pos_inffp(8, 23), pos_inffp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: subtract(pos_inffp(8, 23), pos_inffp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- multiply(pos_inffp(8, 23), zerofp(8, 23))
    -- inf*0 -> qnanfp (:930-936)
    z := multiply(pos_inffp(8, 23), zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: multiply(pos_inffp(8, 23), zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- multiply(to_float(0, 8, 23), to_float(-5, 8, 23))
    -- 0 * -5 -> -0 (sign l xor r)
    z := multiply(to_float(0, 8, 23), to_float(-5, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float13: multiply(to_float(0, 8, 23), to_float(-5, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- multiply(neg_inffp(8, 23), to_float(-2, 8, 23))
    -- -inf * -2 -> +inf (:937-943)
    z := multiply(neg_inffp(8, 23), to_float(-2, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float13: multiply(neg_inffp(8, 23), to_float(-2, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- multiply(to_float(3, 8, 23), to_float(-7, 8, 23))
    -- -21.0
    z := multiply(to_float(3, 8, 23), to_float(-7, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"C1A80000" report "float13: multiply(to_float(3, 8, 23), to_float(-7, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"C1A80000";
    -- divide(zerofp(8, 23), zerofp(8, 23))
    -- 0/0 -> qnanfp (:1178-1183)
    z := divide(zerofp(8, 23), zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: divide(zerofp(8, 23), zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- divide(to_float(1, 8, 23), zerofp(8, 23))
    -- 1/0 -> +inf (:1185-1193, report severity error)
    z := divide(to_float(1, 8, 23), zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float13: divide(to_float(1, 8, 23), zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- divide(to_float(1, 8, 23), neg_zerofp(8, 23))
    -- 1/-0 -> -inf
    z := divide(to_float(1, 8, 23), neg_zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float13: divide(to_float(1, 8, 23), neg_zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- divide(pos_inffp(8, 23), pos_inffp(8, 23))
    -- inf/inf -> qnanfp (:1166-1171)
    z := divide(pos_inffp(8, 23), pos_inffp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: divide(pos_inffp(8, 23), pos_inffp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- divide(to_float(1, 8, 23), to_float(3, 8, 23))
    -- RNE of 1/3
    z := divide(to_float(1, 8, 23), to_float(3, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"3EAAAAAB" report "float13: divide(to_float(1, 8, 23), to_float(3, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"3EAAAAAB";
    -- divide(to_float(10, 8, 23), to_float(3, 8, 23))
    -- RNE of 10/3
    z := divide(to_float(10, 8, 23), to_float(3, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"40555555" report "float13: divide(to_float(10, 8, 23), to_float(3, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"40555555";
    -- divide(to_float(-5, 8, 23), pos_inffp(8, 23))
    -- -5/inf -> -0 (:1172-1177)
    z := divide(to_float(-5, 8, 23), pos_inffp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float13: divide(to_float(-5, 8, 23), pos_inffp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- divide(nanfp(8, 23), to_float(1, 8, 23))
    -- nan/x -> qnanfp (:1198-1201)
    z := divide(nanfp(8, 23), to_float(1, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: divide(nanfp(8, 23), to_float(1, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- ==== finite :4905-4916 (the body returns true only for pos_inf and neg_inf) ====
    -- finite(to_float(3, 8, 23))
    -- pos_normal -> false
    bl := finite(to_float(3, 8, 23));
    assert bl = false report "float13: finite(to_float(3, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- finite(to_float(-3, 8, 23))
    -- neg_normal -> false
    bl := finite(to_float(-3, 8, 23));
    assert bl = false report "float13: finite(to_float(-3, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- finite(pos_inffp(8, 23))
    -- pos_inf -> true
    bl := finite(pos_inffp(8, 23));
    assert bl = true report "float13: finite(pos_inffp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- finite(neg_inffp(8, 23))
    -- neg_inf -> true
    bl := finite(neg_inffp(8, 23));
    assert bl = true report "float13: finite(neg_inffp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- finite(zerofp(8, 23))
    -- pos_zero -> false
    bl := finite(zerofp(8, 23));
    assert bl = false report "float13: finite(zerofp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- finite(nanfp(8, 23))
    -- nan -> false
    bl := finite(nanfp(8, 23));
    assert bl = false report "float13: finite(nanfp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== isnan :4919-4932 ====
    -- isnan(nanfp(8, 23))
    -- nan -> true
    bl := isnan(nanfp(8, 23));
    assert bl = true report "float13: isnan(nanfp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- isnan(qnanfp(8, 23))
    -- quiet_nan -> true
    bl := isnan(qnanfp(8, 23));
    assert bl = true report "float13: isnan(qnanfp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- isnan(pos_inffp(8, 23))
    -- pos_inf -> false
    bl := isnan(pos_inffp(8, 23));
    assert bl = false report "float13: isnan(pos_inffp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- isnan(to_float(3, 8, 23))
    -- normal -> false
    bl := isnan(to_float(3, 8, 23));
    assert bl = false report "float13: isnan(to_float(3, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- isnan(zerofp(8, 23))
    -- zero -> false
    bl := isnan(zerofp(8, 23));
    assert bl = false report "float13: isnan(zerofp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== unordered :4888-4902 ====
    -- unordered(nanfp(8, 23), to_float(1, 8, 23))
    -- nan operand
    bl := unordered(nanfp(8, 23), to_float(1, 8, 23));
    assert bl = true report "float13: unordered(nanfp(8, 23), to_float(1, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- unordered(to_float(1, 8, 23), qnanfp(8, 23))
    -- quiet_nan operand
    bl := unordered(to_float(1, 8, 23), qnanfp(8, 23));
    assert bl = true report "float13: unordered(to_float(1, 8, 23), qnanfp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- unordered(to_float(1, 8, 23), to_float(2, 8, 23))
    -- ordered
    bl := unordered(to_float(1, 8, 23), to_float(2, 8, 23));
    assert bl = false report "float13: unordered(to_float(1, 8, 23), to_float(2, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- unordered(pos_inffp(8, 23), to_float(1, 8, 23))
    -- infinity is ordered
    bl := unordered(pos_inffp(8, 23), to_float(1, 8, 23));
    assert bl = false report "float13: unordered(pos_inffp(8, 23), to_float(1, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- unordered(zerofp(8, 23), neg_zerofp(8, 23))
    -- zeros are ordered
    bl := unordered(zerofp(8, 23), neg_zerofp(8, 23));
    assert bl = false report "float13: unordered(zerofp(8, 23), neg_zerofp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== is_negative :1825-1829 (sign bit; -0 counts as negative) ====
    -- is_negative(neg_zerofp(8, 23))
    -- sign bit set
    bl := is_negative(neg_zerofp(8, 23));
    assert bl = true report "float13: is_negative(neg_zerofp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- is_negative(zerofp(8, 23))
    -- sign bit clear
    bl := is_negative(zerofp(8, 23));
    assert bl = false report "float13: is_negative(zerofp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- is_negative(to_float(-3, 8, 23))
    -- -3
    bl := is_negative(to_float(-3, 8, 23));
    assert bl = true report "float13: is_negative(to_float(-3, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- is_negative(neg_inffp(8, 23))
    -- -inf
    bl := is_negative(neg_inffp(8, 23));
    assert bl = true report "float13: is_negative(neg_inffp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- is_negative(to_float(3, 8, 23))
    -- 3
    bl := is_negative(to_float(3, 8, 23));
    assert bl = false report "float13: is_negative(to_float(3, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== to_slv :404-407 ====
    -- to_slv(to_float(1, 8, 23))
    -- bits of 1.0
    bs := to_slv(to_float(1, 8, 23));
    assert bs = x"3F800000" report "float13: to_slv(to_float(1, 8, 23)) got " & to_hstring(bs) severity error;
    ok := ok and bs = x"3F800000";
    -- to_slv(to_float(-2, 8, 23))
    -- bits of -2.0
    bs := to_slv(to_float(-2, 8, 23));
    assert bs = x"C0000000" report "float13: to_slv(to_float(-2, 8, 23)) got " & to_hstring(bs) severity error;
    ok := ok and bs = x"C0000000";
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
