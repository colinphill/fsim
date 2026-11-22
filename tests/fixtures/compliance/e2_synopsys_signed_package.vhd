-- fsim: top=e2_synopsys_signed_package(tb) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys IEEE.STD_LOGIC_SIGNED (package body): its operators, SHL, SHR and
-- CONV_INTEGER read a STD_LOGIC_VECTOR as SIGNED.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_signed.all;

entity e2_synopsys_signed_package is
end entity;

architecture tb of e2_synopsys_signed_package is
begin
    process
        variable a : std_logic_vector(7 downto 0) := "11111100";
        variable b : std_logic_vector(7 downto 0) := "00000010";
    begin
        assert conv_integer(a) = -4 severity failure;
        assert conv_integer(b) = 2 severity failure;
        assert conv_integer(a(7 downto 4)) = -1 severity failure;
        assert (a + b) = "11111110" severity failure;
        assert (a - b) = "11111010" severity failure;
        -- "*" returns L'length + R'length elements.
        assert (a * b) = "1111111111111000" severity failure;
        assert abs a = "00000100" severity failure;
        assert -b = "11111110" severity failure;
        assert a < b severity failure;
        assert a < 0 severity failure;
        assert shr(a, "00000010") = "11111111" severity failure;
        assert shl(a, "00000010") = "11110000" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
