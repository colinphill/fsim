-- fsim: top=m44_runtime_sized_numeric(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.8.5 and G.2 (IEEE.NUMERIC_STD and its body) on operands
-- whose lengths are known only when a subprogram is called (5.3.2.2,
-- 14.4.2.5): arithmetic, relational, shift, rotate, RESIZE, TO_UNSIGNED and
-- TO_SIGNED with UNSIGNED and SIGNED locals sized by a function argument
-- and by the length of a STRING argument, mixed with static vectors,
-- elements and integers (F-K-V120). Confirmed on Vivado xsim 2025.2.1,
-- except "/" and "mod" (L: NATURAL; R: UNSIGNED) with n = 4, where the
-- integer needs more elements than the vector: the body (A.24, A.36)
-- computes in UNSIGNED_NUM_BITS(L) elements and gives 2 and 1; xsim's
-- built-in package gives 0.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m44_runtime_sized_numeric is
end entity m44_runtime_sized_numeric;

architecture t of m44_runtime_sized_numeric is
begin
  process
    variable failures : natural := 0;

    procedure check(name : string; got, expected : integer) is
    begin
      if got /= expected then
        report name & " = " & integer'image(got) & ", expected "
          & integer'image(expected) severity error;
        failures := failures + 1;
      end if;
    end procedure;

    -- Arithmetic of n-element UNSIGNED values, with integers and an element.
    procedure arith(n : integer) is
      variable a : unsigned(n - 1 downto 0) := to_unsigned(11, n);
      variable b : unsigned(n - 1 downto 0) := to_unsigned(6, n);
      variable w : unsigned(2 * n - 1 downto 0);
      variable r : unsigned(n - 1 downto 0);
      constant one : std_ulogic := '1';
    begin
      r := a + b;
      check("a+b", to_integer(r), 17 mod 2 ** n);
      r := a - b;
      check("a-b", to_integer(r), 5);
      r := b - a;
      check("b-a", to_integer(r), 2 ** n - 5);
      w := a * b;
      check("a*b", to_integer(w), 66);
      r := a / b;
      check("a/b", to_integer(r), 1);
      r := a rem b;
      check("a rem b", to_integer(r), 5);
      r := a mod 4;
      check("a mod 4", to_integer(r), 3);
      r := 20 - a;
      check("20-a", to_integer(r), 9);
      r := a + 1;
      check("a+1", to_integer(r), 12);
      r := a + one;
      check("a+'1'", to_integer(r), 12);
      w := 3 * a;
      check("3*a", to_integer(w), 33);
      r := 23 / a;
      check("23/a", to_integer(r), 2);
      r := 23 mod a;
      check("23 mod a", to_integer(r), 1);
    end procedure;

    -- SIGNED: abs, negation, division, rem and mod with signs, a static
    -- operand of another length.
    procedure sarith(n : integer) is
      variable a : signed(n - 1 downto 0) := to_signed(-7, n);
      variable b : signed(1 to n) := to_signed(3, n);
      variable s : signed(3 downto 0) := "0010";
      variable r : signed(n - 1 downto 0);
      variable w : signed(2 * n - 1 downto 0);
    begin
      r := abs a;
      check("abs a", to_integer(r), 7);
      r := -b;
      check("-b", to_integer(r), -3);
      r := a / b;
      check("a/b", to_integer(r), -2);
      r := a mod b;
      check("a mod b", to_integer(r), 2);
      r := a rem b;
      check("a rem b", to_integer(r), -1);
      r := a + s;
      check("a+s", to_integer(r), -5);
      r := s - a;
      check("s-a", to_integer(r), 9);
      w := a * 2;
      check("a*2", to_integer(w), -14);
      r := a mod (-3);
      check("a mod -3", to_integer(r), -1);
      r := a - (-4);
      check("a-(-4)", to_integer(r), -3);
    end procedure;

    -- Relations, STD_MATCH, shifts, rotates and RESIZE.
    procedure rel(s : string) is
      variable a : unsigned(s'length - 1 downto 0) := (others => '0');
      variable b : unsigned(s'length + 1 downto 0) := (others => '1');
      variable c : signed(s'length - 1 downto 0) := (others => '1');
      variable x : unsigned(s'length - 1 downto 0);
      variable y : signed(s'length - 1 downto 0);
    begin
      a(0) := '1';
      a(a'left) := '1';
      -- s'length = 4: a = 1001 (9), b = 111111 (63), c = -1.
      check("a<b", boolean'pos(a < b), 1);
      check("a<=9", boolean'pos(a <= 9), 1);
      check("a>8", boolean'pos(a > 8), 1);
      check("a>9", boolean'pos(a > 9), 0);
      check("c>=-1", boolean'pos(c >= -1), 1);
      check("a=9", boolean'pos(a = 9), 1);
      check("c/=-2", boolean'pos(c /= -2), 1);
      check("a=b", boolean'pos(a = b), 0);
      check("b>a", boolean'pos(b > a), 1);
      check("16>a", boolean'pos(16 > a), 1);
      check("a<100", boolean'pos(a < 100), 1);
      check("std_match", boolean'pos(std_match(a, unsigned'("1--1"))), 1);
      check("std_match 2", boolean'pos(std_match(a, unsigned'("0--1"))), 0);
      x := shift_left(a, 1);
      check("shift_left", to_integer(x), 2);
      x := shift_right(a, 1);
      check("shift_right", to_integer(x), 4);
      x := rotate_left(a, 1);
      check("rotate_left", to_integer(x), 3);
      x := rotate_right(a, 1);
      check("rotate_right", to_integer(x), 12);
      y := shift_right(c, 2);
      check("shift_right signed", to_integer(y), -1);
      y := shift_left(c, 2);
      check("shift_left signed", to_integer(y), -4);
      x := a sll 2;
      check("sll", to_integer(x), 4);
      x := a srl 3;
      check("srl", to_integer(x), 1);
      x := a ror 2;
      check("ror", to_integer(x), 6);
      x := a rol 6;
      check("rol", to_integer(x), 6);
      x := a sll -1;
      check("sll -1", to_integer(x), 4);
      check("resize 2", to_integer(resize(a, 2)), 1);
      check("resize 7", to_integer(resize(c, 7)), -1);
      check("resize signed 2", to_integer(resize(signed(a), 2)), -1);
    end procedure;

    -- TO_UNSIGNED and TO_SIGNED with a size known only at run time.
    procedure conv(n : integer) is
      variable u : unsigned(n - 1 downto 0) := to_unsigned(5, n);
      variable v : signed(n downto 0) := to_signed(-3, n + 1);
    begin
      check("u", to_integer(u), 5);
      check("v", to_integer(v), -3);
      check("to_unsigned", to_integer(to_unsigned(13, n)), 13);
      check("to_signed", to_integer(to_signed(-3, n + 1)), -3);
      check("resize n", to_integer(resize(v, n + 3)), -3);
    end procedure;
    variable n : integer := 5;
  begin
    arith(n);
    arith(4);
    sarith(n);
    rel("abcd");
    conv(4);
    n := 6;
    conv(n);
    if failures = 0 then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture t;
