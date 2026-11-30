-- fsim-expect-run: top=m44_numeric_zero_divisor_runtime_sized std=2008
-- fsim-expect-text: VHDL array index 4 is outside the index range 3 downto 0
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.8.5 and G.2: "/" of IEEE.NUMERIC_STD by a zero UNSIGNED
-- divisor no longer than the dividend, both sized by the length of a
-- STRING argument (14.4.2.5). The body's DIVMOD reports "DIV, MOD, or REM
-- by zero" (severity error) and then assigns QUOT(NUM'LENGTH), an index
-- outside QUOT's range (8.4): an error that stops the run. Vivado xsim
-- 2025.2.1 evaluates the call at elaboration and stops with the same index
-- failure (index 4 is out of array constraint 3 downto 0, numeric_std
-- body line 178).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m44_numeric_zero_divisor_runtime_sized is
end entity m44_numeric_zero_divisor_runtime_sized;

architecture t of m44_numeric_zero_divisor_runtime_sized is
begin
  process
    procedure divide(s : string) is
      variable a : unsigned(s'length - 1 downto 0) := to_unsigned(9, s'length);
      variable z : unsigned(s'length - 1 downto 0) := (others => '0');
      variable q : unsigned(s'length - 1 downto 0);
    begin
      q := a / z;
      report "after the division: " & to_string(q);
    end procedure;
  begin
    report "before";
    divide("abcd");
    wait;
  end process;
end architecture t;
