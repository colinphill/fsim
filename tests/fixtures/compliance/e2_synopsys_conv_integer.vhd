-- fsim: top=e2_synopsys_conv_integer(tb) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Synopsys IEEE.STD_LOGIC_ARITH CONV_INTEGER (package body, as the owner
-- decided 11-21, bodies are the semantics): INTEGER passes through; UNSIGNED
-- reads its elements as an unsigned value, SIGNED as two's complement
-- ('1' and 'H' are 1, '0' and 'L' are 0, tbl_BINARY); a metavalue element is
-- converted to 0 with a warning.  CHANGED RESULT versus the projected
-- package: conv_integer (SIGNED slice of all ones) is -1, not 255.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_synopsys_conv_integer is
end entity;

architecture tb of e2_synopsys_conv_integer is
begin
    process
        variable s8 : signed(7 downto 0) := "11111111";
        variable v16 : std_logic_vector(15 downto 0) := "1111111111111111";
        variable u8 : unsigned(7 downto 0) := "00000101";
        variable hl : std_logic_vector(3 downto 0) := "H0LH";
        variable x4 : std_logic_vector(3 downto 0) := "1X01";
        variable i : integer;
    begin
        assert conv_integer(7) = 7 severity failure;
        assert conv_integer(-7) = -7 severity failure;
        assert conv_integer(u8) = 5 severity failure;
        assert conv_integer(s8) = -1 severity failure;
        assert conv_integer(signed(v16(7 downto 0))) = -1 severity failure;
        assert conv_integer(unsigned(v16(7 downto 0))) = 255 severity failure;
        assert conv_integer(unsigned(v16(14 downto 0))) = 32767
            severity failure;
        assert conv_integer(signed(v16)) = -1 severity failure;
        -- 'H' reads as '1', 'L' as '0'.
        assert conv_integer(unsigned(hl)) = 9 severity failure;
        -- STD_ULOGIC: SMALL_INT 0 or 1.
        assert conv_integer('1') = 1 severity failure;
        assert conv_integer('0') = 0 severity failure;
        assert conv_integer('H') = 1 severity failure;
        -- A metavalue element is 0 (the others keep their value): "1X01"
        -- reads as "1001" (body :2007-2032).
        i := conv_integer(unsigned(x4));
        assert i = 9 severity failure;
        i := conv_integer(signed'("X1111111"));
        assert i = 127 severity failure;
        -- Largest accepted lengths: UNSIGNED 31 elements, SIGNED 32.
        assert conv_integer(unsigned'("1111111111111111111111111111111"))
            = 2147483647 severity failure;
        assert conv_integer(signed'("10000000000000000000000000000000"))
            = integer'low severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
