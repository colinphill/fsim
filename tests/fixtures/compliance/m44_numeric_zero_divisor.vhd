-- fsim: top=m44_numeric_zero_divisor(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.8.5 and G.2: "/" and "rem" of IEEE.NUMERIC_STD by a
-- zero UNSIGNED divisor longer than the dividend. The body's DIVMOD reports
-- "DIV, MOD, or REM by zero" (severity error), then one "internal error in
-- the division algorithm" (severity error) per '1' element of the dividend,
-- and returns a quotient of '1' elements and the dividend as the remainder;
-- with operands sized by a subprogram argument and with static operands.
-- The reports are listed in m44_numeric_zero_divisor.expected-errors.
-- The body is normative (G.2); Vivado xsim 2025.2.1's built-in package
-- instead stops at the first division with a severity failure "DIV, MOD,
-- or REM by zero", so only that report is confirmed there.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m44_numeric_zero_divisor is
end entity m44_numeric_zero_divisor;

architecture t of m44_numeric_zero_divisor is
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

    procedure sized(n : natural) is
      variable a : unsigned(n - 1 downto 0) := to_unsigned(5, n);
      variable z : unsigned(n + 1 downto 0) := (others => '0');
      variable q : unsigned(n - 1 downto 0);
      variable r : unsigned(n + 1 downto 0);
    begin
      q := a / z;
      check("sized a/z", to_integer(q), 2 ** n - 1);
      r := a rem z;
      check("sized a rem z", to_integer(r), 5);
    end procedure;

    variable sa : unsigned(3 downto 0) := "0101";
    variable sz : unsigned(5 downto 0) := (others => '0');
    variable sq : unsigned(3 downto 0);
    variable sr : unsigned(5 downto 0);
  begin
    sized(4);
    sq := sa / sz;
    check("static sa/sz", to_integer(sq), 15);
    sr := sa rem sz;
    check("static sa rem sz", to_integer(sr), 5);
    if failures = 0 then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture t;
