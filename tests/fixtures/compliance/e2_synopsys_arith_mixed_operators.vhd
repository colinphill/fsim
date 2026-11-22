-- fsim: top=e2_synopsys_arith_mixed_operators(tb) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys IEEE.STD_LOGIC_ARITH declares the operators of UNSIGNED with
-- SIGNED and of either with INTEGER (package declaration; IEEE 1076-2019
-- 12.3, 12.5): the UNSIGNED operand converts to a SIGNED one element longer
-- (CONV_SIGNED), so the unsigned value stays nonnegative.
-- CHANGED RESULT: "signed < unsigned" was rejected with FSIM-ELAB-066.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_synopsys_arith_mixed_operators is
end entity;

architecture tb of e2_synopsys_arith_mixed_operators is
begin
    process
        variable u : unsigned(3 downto 0) := "1111";
        variable s : signed(3 downto 0) := "1111";
        variable r : signed(4 downto 0);
    begin
        -- u = 15, s = -1.
        assert s < u severity failure;
        assert u > s severity failure;
        assert s <= u severity failure;
        assert u >= s severity failure;
        assert not (u < s) severity failure;
        assert u /= s severity failure;
        assert not (u = s) severity failure;
        assert u = 15 severity failure;
        assert s = -1 severity failure;
        assert u > 14 severity failure;
        -- UNSIGNED + SIGNED is SIGNED of max (u'length + 1, s'length).
        r := u + s;
        assert r = 14 severity failure;
        r := s + u;
        assert r = 14 severity failure;
        r := u - s;
        assert r = 16 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
