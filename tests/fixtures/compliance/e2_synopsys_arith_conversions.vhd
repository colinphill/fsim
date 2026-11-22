-- fsim: top=e2_synopsys_arith_conversions(tb) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys IEEE.STD_LOGIC_ARITH CONV_UNSIGNED, CONV_SIGNED,
-- CONV_STD_LOGIC_VECTOR, EXT and SXT (package body): the extension is that of
-- the overload of ARG's type (SIGNED and INTEGER extend with the sign;
-- UNSIGNED, STD_ULOGIC and STD_LOGIC_VECTOR (EXT) with zeros; SXT with the
-- sign); a result is (SIZE-1 downto 0), null for SIZE <= 0; a metavalue in
-- ARG makes every element of the result 'X'; 'H' and 'L' read as '1', '0'.
-- CHANGED RESULT: CONV_SIGNED (UNSIGNED, n) zero extends (the projected
-- package sign extended); a SIZE below one is a null array (was an error).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_synopsys_arith_conversions is
end entity;

architecture tb of e2_synopsys_arith_conversions is
begin
    process
        variable u4 : unsigned(3 downto 0) := "1010";
        variable s4 : signed(3 downto 0) := "1010";
        variable v4 : std_logic_vector(3 downto 0) := "1010";
        variable hl : unsigned(3 downto 0) := "H0LH";
        variable x4 : unsigned(3 downto 0) := "10X0";
        variable u8 : unsigned(7 downto 0);
        variable s8 : signed(7 downto 0);
        variable w8 : std_logic_vector(7 downto 0);
        variable u2 : unsigned(1 downto 0);
        variable n : std_logic_vector(0 downto 1);
    begin
        -- INTEGER: two's complement of the value.
        u8 := conv_unsigned(-2, 8);
        assert std_logic_vector(u8) = "11111110" severity failure;
        s8 := conv_signed(-2, 8);
        assert std_logic_vector(s8) = "11111110" severity failure;
        w8 := conv_std_logic_vector(5, 8);
        assert w8 = "00000101" severity failure;
        -- UNSIGNED extends with zeros, also into SIGNED.
        s8 := conv_signed(u4, 8);
        assert std_logic_vector(s8) = "00001010" severity failure;
        u8 := conv_unsigned(u4, 8);
        assert std_logic_vector(u8) = "00001010" severity failure;
        w8 := conv_std_logic_vector(u4, 8);
        assert w8 = "00001010" severity failure;
        -- SIGNED extends with the sign, also into UNSIGNED.
        s8 := conv_signed(s4, 8);
        assert std_logic_vector(s8) = "11111010" severity failure;
        u8 := conv_unsigned(s4, 8);
        assert std_logic_vector(u8) = "11111010" severity failure;
        w8 := conv_std_logic_vector(s4, 8);
        assert w8 = "11111010" severity failure;
        -- Truncation keeps the low elements.
        u2 := conv_unsigned(u4, 2);
        assert std_logic_vector(u2) = "10" severity failure;
        -- STD_ULOGIC.
        u8 := conv_unsigned('1', 8);
        assert std_logic_vector(u8) = "00000001" severity failure;
        s8 := conv_signed('1', 8);
        assert std_logic_vector(s8) = "00000001" severity failure;
        u8 := conv_unsigned('X', 8);
        assert std_logic_vector(u8) = "XXXXXXXX" severity failure;
        -- EXT and SXT of a STD_LOGIC_VECTOR.
        w8 := ext(v4, 8);
        assert w8 = "00001010" severity failure;
        w8 := sxt(v4, 8);
        assert w8 = "11111010" severity failure;
        -- MAKE_BINARY: 'H' is '1', 'L' is '0'; a metavalue makes every
        -- element 'X'.
        w8 := conv_std_logic_vector(hl, 8);
        assert w8 = "00001001" severity failure;
        u8 := conv_unsigned(x4, 8);
        assert std_logic_vector(u8) = "XXXXXXXX" severity failure;
        -- A SIZE below one is a null array (SIZE-1 downto 0).
        n := ext(v4, 0);
        assert n'length = 0 severity failure;
        n := sxt(v4, -3);
        assert n'length = 0 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
