-- fsim-expect-run: top=m45_numeric_natural_zero_divisor std=2008
-- fsim-expect-text: VHDL array index 4 is outside the index range 3 downto 0
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.8.5 and G.2: "/"(UNSIGNED, NATURAL) of IEEE.NUMERIC_STD
-- converts the NATURAL divisor with TO_UNSIGNED and divides in DIVMOD,
-- which reports "DIV, MOD, or REM by zero" (severity error) and then
-- assigns QUOT(NUM'LENGTH), an index outside QUOT's range (8.4): an error
-- that stops the run. The divisor is a signal of a subtype narrower than
-- NATURAL, zero only when the statement runs (F-K-V164: not reproduced on
-- m45 main; this pins the NATURAL-divisor path). Vivado xsim 2025.2.1
-- reports the zero divisor and stops.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m45_numeric_natural_zero_divisor is
end entity m45_numeric_natural_zero_divisor;

architecture t of m45_numeric_natural_zero_divisor is
  subtype small is natural range 0 to 7;
  signal d : small := 3;
begin
  d <= 0 after 1 ns;
  process
    variable u : unsigned(3 downto 0) := "1001";
    variable r : unsigned(3 downto 0);
  begin
    r := u / d;
    report "first quotient " & to_string(r);
    wait for 2 ns;
    r := u / d;
    report "after the division: " & to_string(r);
    wait;
  end process;
end architecture t;
