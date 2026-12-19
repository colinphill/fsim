-- SPDX-License-Identifier: Apache-2.0
-- The matching equality ?= of two 100-bit STD_LOGIC_VECTOR elements of an
-- array formal (IEEE 1076-2019 9.2.3): a pair with no known mismatch and a
-- 'U' gives 'U', also when two-state code computes it and hands the result
-- over to the full code (its 'U' mask travels with it), stored into a
-- string image or into one bit of a wide variable.
library ieee;
use ieee.std_logic_1164.all;

package p is
    subtype w_t is std_logic_vector(99 downto 0);
    type arr_t is array (0 to 3) of w_t;
    function mimg(v : arr_t; i, j : natural) return string;
    function mbit(v : arr_t; i, j : natural) return w_t;
end package;

package body p is
    function mimg(v : arr_t; i, j : natural) return string is
    begin return std_logic'image(v(i) ?= v(j)); end function;
    function mbit(v : arr_t; i, j : natural) return w_t is
        variable r : w_t := (others => '0');
    begin
        r(77) := v(i) ?= v(j);
        return r;
    end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.p.all;

entity top is end entity;

architecture test of top is
begin
    process
        variable v : arr_t;   -- v(2) stays all 'U'
        variable w : w_t;
    begin
        v(0) := (others => '0');
        v(1) := (others => '1');
        report "calls img " & mimg(v, 0, 0) & mimg(v, 0, 1) & mimg(v, 0, 2);
        w := mbit(v, 0, 0);
        w := mbit(v, 0, 2);
        report "calls bit " & to_string(w(79 downto 76));
        wait;
    end process;
end architecture;
