-- fsim: top=m45_slice_bound_user_plus(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5, 12.3, 16.2.3: a slice bound computed by a user "+"
-- (declared beside its type, so it hides the predefined one) is that
-- function's value: v(lo to lo + 2) with this "+" adding one more is
-- v(3 to 6), of length 4, in 'LENGTH, 'IMAGE and an assignment, with a
-- literal or a variable operand. F-K-V100 re-measured (m45): not
-- reproduced. Vivado xsim 2025.2.1 passes every check.
-- (With a user "+"(idx, integer) visible beside the predefined one,
-- lo + 2 is ambiguous (9.3.6: the context determines no unique target type
-- for the literal's implicit conversion; 12.5), which fsim reports
-- (FSIM-VHDL-TYPE-002) and xsim accepts.)
package m45_slice_bound_user_plus_p is
  type idx is range 0 to 15;
  type arr is array (idx range <>) of bit;
  function "+"(a, b : idx) return idx;
end package;
package body m45_slice_bound_user_plus_p is
  function "+"(a, b : idx) return idx is
  begin
    return idx(integer(a) + integer(b) + 1);
  end function;
end package body;
use work.m45_slice_bound_user_plus_p.all;
entity m45_slice_bound_user_plus is end entity;
architecture t of m45_slice_bound_user_plus is
begin
  process
    variable v : arr(0 to 15) := (others => '1');
    variable lo : idx := 3;
    variable two : idx := 2;
    variable s : arr(0 to 3);
  begin
    assert v(lo to lo + 2)'length = 4 report "FAIL: literal 'length" severity failure;
    assert v(lo to lo + two)'length = 4 report "FAIL: variable 'length" severity failure;
    assert integer'image(v(lo to lo + 2)'length) = "4" report "FAIL: 'image" severity failure;
    s := v(lo to lo + 2);
    assert s = "1111" report "FAIL: assignment" severity failure;
    assert idx'image(lo + 2) = "6" report "FAIL: bound" severity failure;
    report "PASS";
    wait;
  end process;
end architecture t;
