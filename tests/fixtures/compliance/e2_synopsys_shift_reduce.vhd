-- fsim: top=e2_synopsys_shift_reduce(tb) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys IEEE.STD_LOGIC_ARITH SHL and SHR, and IEEE.STD_LOGIC_MISC
-- AND_REDUCE, NAND_REDUCE, OR_REDUCE, NOR_REDUCE, XOR_REDUCE and XNOR_REDUCE
-- (package bodies).  SHL fills with zeros, SHR of UNSIGNED with zeros and of
-- SIGNED with the sign element; the reductions of a null array are the
-- operator's identity.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;
use ieee.std_logic_misc.all;

entity e2_synopsys_shift_reduce is
end entity;

architecture tb of e2_synopsys_shift_reduce is
begin
    process
        variable u : unsigned(7 downto 0) := "10010110";
        variable s : signed(7 downto 0) := "10010110";
        variable count : unsigned(2 downto 0) := "011";
        variable ones : std_logic_vector(3 downto 0) := "1111";
        variable mixed : std_logic_vector(3 downto 0) := "1011";
        variable unknown : std_logic_vector(3 downto 0) := "11X1";
        variable nulls : std_logic_vector(0 downto 1);
    begin
        assert std_logic_vector(shl(u, count)) = "10110000" severity failure;
        assert std_logic_vector(shr(u, count)) = "00010010" severity failure;
        assert std_logic_vector(shl(s, count)) = "10110000" severity failure;
        assert std_logic_vector(shr(s, count)) = "11110010" severity failure;
        assert and_reduce(ones) = '1' severity failure;
        assert nand_reduce(ones) = '0' severity failure;
        assert or_reduce(mixed) = '1' severity failure;
        assert nor_reduce(mixed) = '0' severity failure;
        assert xor_reduce(mixed) = '1' severity failure;
        assert xnor_reduce(mixed) = '0' severity failure;
        assert and_reduce(unknown) = 'X' severity failure;
        assert and_reduce(nulls) = '1' severity failure;
        assert nand_reduce(nulls) = '0' severity failure;
        assert or_reduce(nulls) = '0' severity failure;
        assert nor_reduce(nulls) = '1' severity failure;
        assert xor_reduce(nulls) = '0' severity failure;
        assert xnor_reduce(nulls) = '1' severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
