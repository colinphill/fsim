-- fsim: top=e2_synopsys_unsigned_package(tb) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys IEEE.STD_LOGIC_UNSIGNED (package body): its operators, SHL, SHR
-- and CONV_INTEGER read a STD_LOGIC_VECTOR as UNSIGNED.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_unsigned.all;

entity e2_synopsys_unsigned_package is
end entity;

architecture tb of e2_synopsys_unsigned_package is
begin
    process
        variable a : std_logic_vector(7 downto 0) := "11111100";
        variable b : std_logic_vector(7 downto 0) := "00000010";
    begin
        assert conv_integer(a) = 252 severity failure;
        assert conv_integer(b) = 2 severity failure;
        assert (a + b) = "11111110" severity failure;
        assert (a - b) = "11111010" severity failure;
        assert a > b severity failure;
        assert not (a < 0) severity failure;
        assert shr(a, "00000010") = "00111111" severity failure;
        assert shl(a, "00000010") = "11110000" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
