-- fsim-expect-run: top=e2_synopsys_conv_integer_too_large std=1993
-- fsim-expect-text: ARG is too large in CONV_INTEGER
-- SPDX-License-Identifier: Apache-2.0
-- STD_LOGIC_ARITH body: CONV_INTEGER (UNSIGNED) asserts ARG'length <= 31 with
-- severity FAILURE ("ARG is too large in CONV_INTEGER"); SIGNED allows 32.
-- CHANGED RESULT: the projected package accepted any width.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_synopsys_conv_integer_too_large is
end entity;

architecture tb of e2_synopsys_conv_integer_too_large is
begin
    process
        variable u32 : unsigned(31 downto 0) := "00000000000000000000000000000000";
        variable i : integer;
    begin
        i := conv_integer(u32);
        report "not reached" severity note;
        wait;
    end process;
end architecture;
