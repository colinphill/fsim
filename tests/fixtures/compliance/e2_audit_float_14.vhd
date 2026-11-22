-- fsim: top=e2_audit_float_14(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- natives that fsim lowers only for locally static operands (calls built from
-- to_float(INTEGER, 8, 23), zerofp/neg_zerofp/nanfp/qnanfp/pos_inffp/neg_inffp(8, 23),
-- add/subtract/multiply/divide): sqrt :1752, finite :4905, isnan :4919,
-- unordered :4888, is_negative :1825, to_slv :404, to_integer :3155 and the
-- named add/subtract/multiply/divide with special operands, against the package
-- body (float_generic_pkg-body.vhdl, ":<line>").
-- (part 2 of 2)
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_14 is
end entity e2_audit_float_14;

architecture t of e2_audit_float_14 is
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
    -- to_slv(neg_zerofp(8, 23))
    -- bits of -0
    bs := to_slv(neg_zerofp(8, 23));
    assert bs = x"80000000" report "float14: to_slv(neg_zerofp(8, 23)) got " & to_hstring(bs) severity error;
    ok := ok and bs = x"80000000";
    -- to_slv(nanfp(8, 23))
    -- nanfp bits (:4945-4961)
    bs := to_slv(nanfp(8, 23));
    assert bs = x"7FC00000" report "float14: to_slv(nanfp(8, 23)) got " & to_hstring(bs) severity error;
    ok := ok and bs = x"7FC00000";
    -- to_slv(qnanfp(8, 23))
    -- qnanfp bits (:4963-4976)
    bs := to_slv(qnanfp(8, 23));
    assert bs = x"7F800001" report "float14: to_slv(qnanfp(8, 23)) got " & to_hstring(bs) severity error;
    ok := ok and bs = x"7F800001";
    -- to_slv(neg_inffp(8, 23))
    -- -inf
    bs := to_slv(neg_inffp(8, 23));
    assert bs = x"FF800000" report "float14: to_slv(neg_inffp(8, 23)) got " & to_hstring(bs) severity error;
    ok := ok and bs = x"FF800000";
    -- ==== to_integer :3155-3226 (round to nearest even; zero, denormal, NaN -> 0; inf -> INTEGER'high/low) ====
    -- to_integer(to_float(5, 8, 23))
    -- 5.0 -> 5
    i := to_integer(to_float(5, 8, 23));
    assert i = 5 report "float14: to_integer(to_float(5, 8, 23)) got " & integer'image(i) severity error;
    ok := ok and i = 5;
    -- to_integer(to_float(-7, 8, 23))
    -- -7
    i := to_integer(to_float(-7, 8, 23));
    assert i = -7 report "float14: to_integer(to_float(-7, 8, 23)) got " & integer'image(i) severity error;
    ok := ok and i = -7;
    -- to_integer(zerofp(8, 23))
    -- pos_zero -> 0 (:3172-3173)
    i := to_integer(zerofp(8, 23));
    assert i = 0 report "float14: to_integer(zerofp(8, 23)) got " & integer'image(i) severity error;
    ok := ok and i = 0;
    -- to_integer(neg_zerofp(8, 23))
    -- neg_zero -> 0
    i := to_integer(neg_zerofp(8, 23));
    assert i = 0 report "float14: to_integer(neg_zerofp(8, 23)) got " & integer'image(i) severity error;
    ok := ok and i = 0;
    -- to_integer(divide(to_float(1, 8, 23), to_float(2, 8, 23)))
    -- 0.5: base=-1, round bit set but fraction zero and fract(24)=0 -> 0 (tie to even; :3189-3195, :3203-3208)
    i := to_integer(divide(to_float(1, 8, 23), to_float(2, 8, 23)));
    assert i = 0 report "float14: to_integer(divide(to_float(1, 8, 23), to_float(2, 8, 23))) got " & integer'image(i) severity error;
    ok := ok and i = 0;
    -- to_integer(divide(to_float(3, 8, 23), to_float(4, 8, 23)))
    -- 0.75 -> 1 (round bit and lower bits)
    i := to_integer(divide(to_float(3, 8, 23), to_float(4, 8, 23)));
    assert i = 1 report "float14: to_integer(divide(to_float(3, 8, 23), to_float(4, 8, 23))) got " & integer'image(i) severity error;
    ok := ok and i = 1;
    -- to_integer(divide(to_float(-5, 8, 23), to_float(2, 8, 23)))
    -- -2.5 -> tie to even -> -2 (:3222)
    i := to_integer(divide(to_float(-5, 8, 23), to_float(2, 8, 23)));
    assert i = -2 report "float14: to_integer(divide(to_float(-5, 8, 23), to_float(2, 8, 23))) got " & integer'image(i) severity error;
    ok := ok and i = -2;
    -- to_integer(divide(to_float(5, 8, 23), to_float(2, 8, 23)))
    -- 2.5 -> 2
    i := to_integer(divide(to_float(5, 8, 23), to_float(2, 8, 23)));
    assert i = 2 report "float14: to_integer(divide(to_float(5, 8, 23), to_float(2, 8, 23))) got " & integer'image(i) severity error;
    ok := ok and i = 2;
    -- to_integer(divide(to_float(7, 8, 23), to_float(2, 8, 23)))
    -- 3.5 -> 4
    i := to_integer(divide(to_float(7, 8, 23), to_float(2, 8, 23)));
    assert i = 4 report "float14: to_integer(divide(to_float(7, 8, 23), to_float(2, 8, 23))) got " & integer'image(i) severity error;
    ok := ok and i = 4;
    -- to_integer(divide(to_float(9, 8, 23), to_float(2, 8, 23)))
    -- 4.5 -> 4
    i := to_integer(divide(to_float(9, 8, 23), to_float(2, 8, 23)));
    assert i = 4 report "float14: to_integer(divide(to_float(9, 8, 23), to_float(2, 8, 23))) got " & integer'image(i) severity error;
    ok := ok and i = 4;
    -- to_integer(divide(to_float(11, 8, 23), to_float(2, 8, 23)))
    -- 5.5 -> 6
    i := to_integer(divide(to_float(11, 8, 23), to_float(2, 8, 23)));
    assert i = 6 report "float14: to_integer(divide(to_float(11, 8, 23), to_float(2, 8, 23))) got " & integer'image(i) severity error;
    ok := ok and i = 6;
    -- to_integer(to_float(16777216, 8, 23))
    -- 2**24 (base >= frac'high branch, :3191-3192)
    i := to_integer(to_float(16777216, 8, 23));
    assert i = 16777216 report "float14: to_integer(to_float(16777216, 8, 23)) got " & integer'image(i) severity error;
    ok := ok and i = 16777216;
    -- to_integer(to_float(2147483520, 8, 23))
    -- largest binary32 below 2**31
    i := to_integer(to_float(2147483520, 8, 23));
    assert i = 2147483520 report "float14: to_integer(to_float(2147483520, 8, 23)) got " & integer'image(i) severity error;
    ok := ok and i = 2147483520;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
