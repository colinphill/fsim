-- fsim: top=vhdl_case_choice_locally_static(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.9, 9.4.2: locally static case choices: a call of a
-- NUMERIC_STD operation with locally static actuals (9.4.2 e), a constant of
-- a locally static subtype (b), an enumeration literal (a), an expression of
-- implicit operators (9.4.2), a range of such bounds, a string literal; in a
-- case statement and a selected signal assignment. Expected values from the
-- LRM; not verified on another simulator.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity vhdl_case_choice_locally_static is
end entity;

architecture sim of vhdl_case_choice_locally_static is
  type color is (red, green, blue);
  constant k : integer := 2;
  constant ku : unsigned(3 downto 0) := "0011";
  signal sel : signed(7 downto 0) := to_signed(3, 8);
  signal u : unsigned(3 downto 0) := "0101";
  signal c : color := green;
  signal i : integer := 2;
  signal o : integer;
begin
  with i select o <= 1 when k, 2 when k + 1 to 10, 0 when others;

  process
    variable hits : integer := 0;
  begin
    wait for 1 ns;
    case sel is
      when to_signed(3, 8) => hits := hits + 1;
      when to_signed(-1, 8) => null;
      when others => null;
    end case;
    case u is
      when ku => null;
      when "0101" => hits := hits + 1;
      when others => null;
    end case;
    case c is
      when red => null;
      when green => hits := hits + 1;
      when blue => null;
    end case;
    case i is
      when k * 2 - 2 => hits := hits + 1;
      when k + 1 to 10 => null;
      when others => null;
    end case;
    assert hits = 4 report "hits " & integer'image(hits) severity failure;
    assert o = 1 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
