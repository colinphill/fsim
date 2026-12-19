-- SPDX-License-Identifier: Apache-2.0
-- Functions branch on STD_ULOGIC fields of an element of an array of
-- records passed to them (IEEE 1076-2019 4.2.1, 16.7): some fields hold
-- 'U' (their default, 6.4.2.2), 'X' or 'Z', others strong 0 and 1, and the
-- tests are the predefined equality of STD_ULOGIC (9.2.3), true only for
-- the same value. A program whose two-state code reads an unknown field
-- hands that read to its full code, so each call returns the value the
-- field gives. The expected values are nvc 1.23.1's.
library ieee;
use ieee.std_logic_1164.all;

package program_calls_unknown_values_pkg is
    type rec_t is record
        cnt : integer;
        data : std_logic_vector(7 downto 0);
        flag : std_logic;
    end record;
    type arr_t is array (0 to 15) of rec_t;
    -- The count, plus one when the flag is '1', plus two when bit 0 of the
    -- data is '0', plus four when the flag is neither '0' nor '1'.
    function score(a : arr_t; i : natural) return integer;
    -- 0 when bit b of the data is '0', 1 when it is '1', 2 otherwise.
    function code_of(a : arr_t; i : natural; b : natural) return integer;
end package;

package body program_calls_unknown_values_pkg is
    function score(a : arr_t; i : natural) return integer is
        variable r : integer := a(i).cnt;
    begin
        if a(i).flag = '1' then
            r := r + 1;
        end if;
        if a(i).data(0) = '0' then
            r := r + 2;
        end if;
        if a(i).flag /= '0' and a(i).flag /= '1' then
            r := r + 4;
        end if;
        return r;
    end function;

    function code_of(a : arr_t; i : natural; b : natural) return integer is
    begin
        if a(i).data(b) = '0' then
            return 0;
        elsif a(i).data(b) = '1' then
            return 1;
        end if;
        return 2;
    end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.program_calls_unknown_values_pkg.all;

entity top is
end entity;

architecture test of top is
begin
    process
        variable v : arr_t;
        variable s : integer := 0;
        variable c : integer := 0;
    begin
        for i in v'range loop
            v(i).cnt := 10 * i;
        end loop;
        v(1).data := "01010101";
        v(1).flag := '1';
        v(2).data := "0101X1U0";
        v(2).flag := 'X';
        v(3).data := "ZZZZ0000";
        v(4).flag := '0';
        v(5).data := "11111110";
        v(5).flag := '1';
        for k in 1 to 30000 loop
            s := (s + score(v, k mod 16)) mod 65521;
            c := (c * 7 + code_of(v, k mod 16, k mod 8)) mod 65521;
        end loop;
        report "calls values s=" & integer'image(s) & " c=" & integer'image(c);
        report "calls codes 1=" & integer'image(code_of(v, 1, 0)) & integer'image(code_of(v, 1, 1))
            & " 2=" & integer'image(code_of(v, 2, 0)) & integer'image(code_of(v, 2, 1))
            & integer'image(code_of(v, 2, 3)) & " 3=" & integer'image(code_of(v, 3, 7))
            & " 6=" & integer'image(code_of(v, 6, 0));
        wait;
    end process;
end architecture;
