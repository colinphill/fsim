-- fsim-expect-run: top=m44_numeric_zero_divisor_static std=2008
-- fsim-expect-text: VHDL array index 4 is outside the index range 3 downto 0
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.8.5 and G.2: "rem" of IEEE.NUMERIC_STD of static
-- UNSIGNED operands by a zero divisor known only when the statement runs.
-- The body's DIVMOD reports "DIV, MOD, or REM by zero" (severity error) and
-- then assigns QUOT(NUM'LENGTH), an index outside QUOT's range (8.4): an
-- error that stops the run (the static result used to be all 'X' with no
-- report). Vivado xsim 2025.2.1 also stops at that division (its kernel
-- ends the run with a fatal error).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m44_numeric_zero_divisor_static is
end entity m44_numeric_zero_divisor_static;

architecture t of m44_numeric_zero_divisor_static is
  signal d : unsigned(3 downto 0) := "0011";
begin
  process
    variable a : unsigned(3 downto 0) := "1001";
    variable r : unsigned(3 downto 0);
  begin
    r := a rem d;
    report "first remainder " & to_string(r);
    d <= "0000";
    wait for 1 ns;
    r := a rem d;
    report "after the division: " & to_string(r);
    wait;
  end process;
end architecture t;
