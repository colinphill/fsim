-- fsim: top=vhdl_case_concatenation_choice(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.9, 9.4.2: a case choice is a locally static expression of
-- the selector's type; a concatenation of string literals (or of a character
-- literal and a string literal) with the predefined "&" is locally static,
-- for a BIT_VECTOR and for a STD_LOGIC_VECTOR selector. Expected values from
-- the LRM; also run on Vivado xsim 2025.2.1 (prints PASS).
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_case_concatenation_choice is
end entity;

architecture test of vhdl_case_concatenation_choice is
begin
    process
        variable v : bit_vector(3 downto 0) := "0110";
        variable u : std_logic_vector(3 downto 0) := "1001";
        variable r, q : integer := 0;
    begin
        case v is
            when "01" & "10" => r := 1;
            when "11" & "11" => r := 2;
            when '1' & "000" => r := 4;
            when others => r := 3;
        end case;
        assert r = 1 severity failure;
        v := "1000";
        case v is
            when "01" & "10" => r := 1;
            when '1' & "000" => r := 4;
            when others => r := 3;
        end case;
        assert r = 4 severity failure;
        case u is
            when "10" & "01" => q := 1;
            when "11" & "11" => q := 2;
            when others => q := 3;
        end case;
        assert q = 1 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
