-- SPDX-License-Identifier: Apache-2.0
-- Functions that read STD_LOGIC_VECTOR fields of an array of records, where
-- the fields hold 'U' (their default, IEEE 1076-2019 6.4.2.2), 'X', 'Z' or
-- 0 and 1. Each function applies one kind of operation to the field: an
-- equality, a relation, an addition, a conversion to INTEGER, a reduction, a
-- shift, a dynamic index, a logical operation of two fields, a slice and a
-- whole-record copy (IEEE 1076-2019 9.2, 16.7, 16.8). Every result
-- reflects the unknown values exactly as the full nine-valued code gives
-- them, whatever code runs the function.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package ops_pkg is
    type rec_t is record
        cnt  : integer;
        data : std_logic_vector(31 downto 0);
    end record;
    type arr_t is array (0 to 63) of rec_t;
    function f_eq(a : arr_t; i : natural) return integer;
    function f_lt(a : arr_t; i : natural) return integer;
    function f_add(a : arr_t; i : natural) return std_logic_vector;
    function f_int(a : arr_t; i : natural) return integer;
    function f_xor(a : arr_t; i : natural) return std_logic;
    function f_sll(a : arr_t; i : natural) return std_logic_vector;
    function f_bit(a : arr_t; i : natural; b : natural) return std_logic;
    function f_and(a : arr_t; i : natural; j : natural) return std_logic_vector;
    function f_slice(a : arr_t; i : natural) return std_logic_vector;
    function f_rec(a : arr_t; i : natural) return rec_t;
    function f_match(a : arr_t; i : natural) return integer;
end package;

package body ops_pkg is
    function f_eq(a : arr_t; i : natural) return integer is
    begin
        if a(i).data = x"0000_0005" then
            return 1;
        end if;
        return 0;
    end function;

    function f_lt(a : arr_t; i : natural) return integer is
    begin
        if unsigned(a(i).data) < 40 then
            return 1;
        end if;
        return 0;
    end function;

    function f_add(a : arr_t; i : natural) return std_logic_vector is
    begin
        return std_logic_vector(unsigned(a(i).data) + 3);
    end function;

    function f_int(a : arr_t; i : natural) return integer is
    begin
        return to_integer(unsigned(a(i).data(11 downto 0)));
    end function;

    function f_xor(a : arr_t; i : natural) return std_logic is
    begin
        return xor a(i).data;
    end function;

    function f_sll(a : arr_t; i : natural) return std_logic_vector is
    begin
        return a(i).data sll 3;
    end function;

    function f_bit(a : arr_t; i : natural; b : natural) return std_logic is
    begin
        return a(i).data(b);
    end function;

    function f_and(a : arr_t; i : natural; j : natural) return std_logic_vector is
    begin
        return a(i).data and a(j).data;
    end function;

    function f_slice(a : arr_t; i : natural) return std_logic_vector is
    begin
        return a(i).data(9 downto 2);
    end function;

    function f_rec(a : arr_t; i : natural) return rec_t is
    begin
        return a(i);
    end function;

    function f_match(a : arr_t; i : natural) return integer is
    begin
        return std_logic'pos(a(i).data(3 downto 0) ?= "0101");
    end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.ops_pkg.all;

entity top is
end entity;

architecture sim of top is
begin
    process
        variable v : arr_t;
        variable h : integer_vector(0 to 10) := (others => 0);
        variable r : rec_t;
        -- A digest of a vector's nine values, position by position.
        impure function digest(x : std_logic_vector) return integer is
            variable d : integer := 0;
        begin
            for k in x'range loop
                d := (d * 7 + std_logic'pos(x(k)) + 1) mod 1000003;
            end loop;
            return d;
        end function;
    begin
        for k in 0 to 63 loop
            v(k).cnt := k;
            case k mod 4 is
                when 0 => null;  -- every bit 'U'
                when 1 => v(k).data := std_logic_vector(to_unsigned(k * 37 mod 64, 32));
                when 2 =>
                    v(k).data := std_logic_vector(to_unsigned(k, 32));
                    v(k).data(3) := 'X';
                when others =>
                    v(k).data := std_logic_vector(to_unsigned(k, 32));
                    v(k).data(0) := 'U';
                    v(k).data(20) := 'Z';
            end case;
        end loop;
        v(5).data := x"0000_0005";
        for round in 1 to 300 loop
            for k in 0 to 63 loop
                h(0) := (h(0) * 3 + f_eq(v, k)) mod 1000003;
                h(1) := (h(1) * 3 + f_lt(v, k)) mod 1000003;
                h(2) := (h(2) * 3 + digest(f_add(v, k))) mod 1000003;
                h(3) := (h(3) * 3 + f_int(v, k)) mod 1000003;
                h(4) := (h(4) * 3 + std_logic'pos(f_xor(v, k))) mod 1000003;
                h(5) := (h(5) * 3 + digest(f_sll(v, k))) mod 1000003;
                h(6) := (h(6) * 3 + std_logic'pos(f_bit(v, k, (k + round) mod 32))) mod 1000003;
                h(7) := (h(7) * 3 + digest(f_and(v, k, (k + 1) mod 64))) mod 1000003;
                h(8) := (h(8) * 3 + digest(f_slice(v, k))) mod 1000003;
                r := f_rec(v, k);
                h(9) := (h(9) * 3 + r.cnt + digest(r.data)) mod 1000003;
                h(10) := (h(10) * 3 + f_match(v, k)) mod 1000003;
            end loop;
            if round = 1 then
                report "calls first " & to_string(h(0)) & " " & to_string(h(1))
                    & " " & to_string(h(2)) & " " & to_string(h(3))
                    & " " & to_string(h(4)) & " " & to_string(h(5));
                report "calls first " & to_string(h(6)) & " " & to_string(h(7))
                    & " " & to_string(h(8)) & " " & to_string(h(9))
                    & " " & to_string(h(10));
            end if;
        end loop;
        report "calls final " & to_string(h(0)) & " " & to_string(h(1))
            & " " & to_string(h(2)) & " " & to_string(h(3))
            & " " & to_string(h(4)) & " " & to_string(h(5));
        report "calls final " & to_string(h(6)) & " " & to_string(h(7))
            & " " & to_string(h(8)) & " " & to_string(h(9))
            & " " & to_string(h(10));
        report "calls add " & to_string(f_add(v, 2)) & " " & to_string(f_add(v, 3));
        report "calls sll " & to_string(f_sll(v, 0)) & " and " & to_string(f_and(v, 1, 2));
        wait;
    end process;
end architecture;
