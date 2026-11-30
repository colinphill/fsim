-- fsim: top=numeric_std_integer_division_warnings(test) std=2019
-- SPDX-License-Identifier: Apache-2.0
--
-- NUMERIC_STD "/", "rem" and "mod" of a vector and an INTEGER or NATURAL
-- convert the integer to MAXIMUM(its NUM_BITS, the vector's length)
-- elements, so they never issue TO_SIGNED's or TO_UNSIGNED's "vector
-- truncated" warning; "/" (L: NATURAL; R: UNSIGNED), "/" (L: INTEGER;
-- R: SIGNED) and "mod" (L: SIGNED; R: INTEGER) warn "Quotient Truncated" or
-- "Modulus Truncated" when their result does not fit the vector's length
-- (IEEE 1076-2019 16.8.5.3, the NUMERIC_STD bodies A.24, A.26 and A.37).
-- The warnings are counted by STD.ENV.GetVhdlAssertCount (16.5.6). The
-- warning counts are not verified on a commercial simulator (Vivado xsim
-- 2025.2.1 issues none of these package-body warnings); the results checked
-- agree with xsim. The operations without a result check only count
-- warnings: xsim stops on "rem" and "mod" with an integer longer than the
-- vector (array sizes do not match) and gives "/" (L: SIGNED; R: INTEGER)
-- a nonzero result where A.25 returns zeros.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity numeric_std_integer_division_warnings is
end entity;

architecture test of numeric_std_integer_division_warnings is
begin
  process
    variable s, q : signed(3 downto 0);
    variable u, uq : unsigned(3 downto 0);
    variable before : natural;
    variable ok : boolean := true;
    procedure expect(added : natural; what : string) is
      constant now_count : natural := std.env.GetVhdlAssertCount(warning);
    begin
      if now_count - before /= added then
        report what & ": " & integer'image(now_count - before)
          & " warnings, expected " & integer'image(added) severity error;
        ok := false;
      end if;
      before := now_count;
    end procedure;
    procedure check(value : boolean; what : string) is
    begin
      if not value then
        report "wrong result, expected " & what severity error;
        ok := false;
      end if;
    end procedure;
  begin
    s := to_signed(5, 4);
    u := to_unsigned(5, 4);
    before := std.env.GetVhdlAssertCount(warning);
    -- No result is truncated: no warning.
    q := s / 300;
    q := s rem 300;
    q := s mod 300;
    q := 300 rem s;
    q := 300 mod s;
    q := (-7) / s;
    check(q = to_signed(-1, 4), "q = -1");
    q := to_signed(-1, 4) mod (-100);
    uq := u / 300;
    check(uq = to_unsigned(0, 4), "uq = 0");
    uq := u rem 300;
    uq := u mod 300;
    uq := 300 rem u;
    uq := 300 mod u;
    uq := 14 / u;
    check(uq = to_unsigned(2, 4), "uq = 2");
    expect(0, "untruncated results");
    -- TO_SIGNED keeps its warning.
    q := to_signed(300, 4);
    expect(1, "TO_SIGNED(300, 4)");
    -- -100 / -1 = 100 needs 8 elements: "Quotient Truncated" (A.26).
    q := (-100) / to_signed(-1, 4);
    check(q = to_signed(4, 4), "q = 4");
    expect(1, "-100 / SIGNED -1");
    -- 100 / 1 = 100 (A.24).
    uq := 100 / to_unsigned(1, 4);
    check(uq = to_unsigned(4, 4), "uq = 4");
    expect(1, "100 / UNSIGNED 1");
    -- 5 mod -100 = -95: "Modulus Truncated" (A.37).
    q := s mod (-100);
    check(q = to_signed(-7, 4), "q = -7");
    expect(1, "SIGNED 5 mod -100");
    if ok then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;
