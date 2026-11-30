-- fsim: top=m45_numeric_dynamic_size(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.8.5.3 (numeric_std): RESIZE's NEW_SIZE and TO_UNSIGNED's
-- and TO_SIGNED's SIZE are NATURAL, any expression; a size known only when
-- the call is evaluated gives the result NEW_SIZE-1 downto 0 then, checked
-- against its target at run time (10.6.2.1). F-K-V179: fsim rejected a size
-- that was not locally static (FSIM-ELAB-VHNUM-002). The sizes come from a
-- signal, so no tool folds them. Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m45_numeric_dynamic_size is
end entity;

architecture a of m45_numeric_dynamic_size is
  signal five : integer := 0;
begin
  five <= 5 after 1 ns;
  p : process
    variable a8 : unsigned(7 downto 0) := x"A5";
    variable s8 : signed(7 downto 0) := x"85";
    variable u8 : unsigned(7 downto 0);
    variable s4 : signed(3 downto 0);
    variable failures : natural := 0;
    procedure check(ok : boolean; what : string) is
    begin
      if not ok then
        report "mismatch " & what severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    wait for 2 ns;
    -- An unsigned operand extends with zeros.
    u8 := resize(a8(3 downto 0), five + 3);
    check(u8 = x"05", "resize unsigned");
    -- A signed operand keeps its sign bit and its low bits.
    s4 := resize(s8, five - 1);
    check(s4 = "1101", "resize signed");
    u8 := to_unsigned(200, five + 3);
    check(to_integer(u8) = 200, "to_unsigned");
    s4 := to_signed(-3, five - 1);
    check(to_integer(s4) = -3, "to_signed");
    -- A context of no fixed length takes the result's own length.
    check(to_integer(resize(a8, five)) = 5, "resize to integer");
    check(resize(a8, five)'length = 5, "resize length");
    check(to_signed(-1, five) = "11111", "to_signed equality");
    if failures = 0 then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture a;
