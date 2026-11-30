-- fsim: top=m41_access_type_operator_chain(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.2, 5.4.1: an access type declared in the design does
-- not change the type or subtype of an expression that names no access
-- value; a chain of sixteen "and" operations of STD_LOGIC_VECTOR and
-- BIT_VECTOR operands elaborates and evaluates like any other expression.
-- Values verified on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;

entity m41_access_type_operator_chain is
end entity;

architecture test of m41_access_type_operator_chain is
    type int_ptr is access integer;
begin
    process
        variable x : std_logic_vector(7 downto 0) := x"5a";
        variable y : bit_vector(7 downto 0) := x"5a";
        variable z : std_logic_vector(7 downto 0) := x"f0";
        variable r : std_logic_vector(7 downto 0);
        variable q : bit_vector(7 downto 0);
        variable p : int_ptr;
    begin
        p := new integer'(3);
        r := x and x and x and x and x and x and x and x
            and x and x and x and x and x and x and x and z;
        q := y and y and y and y and y and y and y and y
            and y and y and y and y and y and y and y and y;
        assert r = x"50" report "r" severity failure;
        assert q = x"5a" report "q" severity failure;
        assert p.all = 3 report "p" severity failure;
        report "A " & to_string(r) & " " & to_string(q) & " " & integer'image(p.all);
        report "PASS";
        wait;
    end process;
end architecture;
