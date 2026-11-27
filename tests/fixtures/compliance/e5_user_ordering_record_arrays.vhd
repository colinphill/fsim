-- fsim: top=e5_user_ordering_record_arrays(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.3, 12.3, 12.5: no predefined ordering operator exists
-- for an array of records; user-declared "<", "<=", ">" and ">=" on such an
-- array are ordinary functions, each call selecting its own (here each
-- compares element 0's F the opposite way, so the predefined meaning would
-- give the other answer).
-- Vivado xsim 2025.2.1 accepts it and prints the same values:
--   x < y = FALSE, x <= y = FALSE, x > y = TRUE, x >= y = TRUE
entity e5_user_ordering_record_arrays is
end entity;

architecture test of e5_user_ordering_record_arrays is
  type rec is record
    f : integer;
  end record;
  type arr is array (0 to 1) of rec;
  function "<" (l, r : arr) return boolean is
  begin
    return l(0).f > r(0).f;
  end function;
  function "<=" (l, r : arr) return boolean is
  begin
    return l(0).f >= r(0).f;
  end function;
  function ">" (l, r : arr) return boolean is
  begin
    return l(0).f < r(0).f;
  end function;
  function ">=" (l, r : arr) return boolean is
  begin
    return l(0).f <= r(0).f;
  end function;
begin
  process
    variable x : arr := (others => (f => 1));
    variable y : arr := (others => (f => 2));
  begin
    report "x < y = " & boolean'image(x < y);
    report "x <= y = " & boolean'image(x <= y);
    report "x > y = " & boolean'image(x > y);
    report "x >= y = " & boolean'image(x >= y);
    assert not (x < y) and not (x <= y) and (x > y) and (x >= y)
      report "user ordering operators not selected" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
