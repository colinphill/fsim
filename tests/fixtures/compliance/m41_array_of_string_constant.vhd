-- fsim: top=m41_array_of_string_constant(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.1, 9.3.2, 9.3.3.3: the elements of an array of
-- STRING values are STRING values whatever characters they hold; a string
-- literal takes its type from its context, so "01" assigned to an element
-- of STRING type is two CHARACTER values, not two BIT values. Process
-- constants, variables and signals of such types keep those values, and a
-- statically indexed element of a constant (9.4.2) is that STRING value
-- in every read: an operand, an initial value, an actual, a concatenation
-- (constants in a process, an architecture and a package). The same holds
-- for an array of a user CHARACTER array and of a user enumeration type
-- whose literals include '0' and '1' (positions, not bits, 5.2.2.1),
-- also of only two such literals in either order (rbit: '1' is position 0)
-- and of '0', '1' and 'Z' (tbit).
-- Values verified on Vivado xsim 2025.2.1.
package m41_array_of_string_constant_pkg is
    type pair_array is array (0 to 1) of string(1 to 2);
    constant pc : pair_array := ("01", "10");
end package;

use work.m41_array_of_string_constant_pkg.all;

entity m41_array_of_string_constant is
end entity;

architecture test of m41_array_of_string_constant is
    type chars is array (positive range <>) of character;
    type char_pairs is array (0 to 1) of chars(1 to 2);
    type abc is ('a', '0', '1');
    type abc_vector is array (natural range <>) of abc;
    type abc_pairs is array (0 to 1) of abc_vector(1 to 2);
    type rbit is ('1', '0');
    type rbit_vector is array (natural range <>) of rbit;
    type rbit_pairs is array (0 to 1) of rbit_vector(1 to 2);
    type tbit is ('0', '1', 'Z');
    type tbit_vector is array (natural range <>) of tbit;
    type tbit_pairs is array (0 to 1) of tbit_vector(1 to 2);
    constant ac : pair_array := ("ab", "cd");
    constant ab : pair_array := ("01", "10");
    signal sb : pair_array := ("01", "1Z");
    function same(s : string) return string is
    begin
        return s;
    end function;
begin
    process
        constant w : char_pairs := ("ab", "cd");
        constant v : pair_array := ("ab", "cd");
        constant b : pair_array := ("01", "10");
        constant cw : char_pairs := ("01", "10");
        constant ca : abc_pairs := ("01", "10");
        constant rp : rbit_pairs := ("10", "01");
        constant rs : rbit_vector(1 to 2) := "10";
        constant tp : tbit_pairs := ("10", "0Z");
        variable rv : rbit_vector(1 to 2) := "01";
        variable vv : pair_array := ("01", "1Z");
        variable v3 : pair_array;
        variable s : string(1 to 2) := b(1);
    begin
        assert w(1)(2) = 'd' and v(1)(2) = 'd' report "element" severity failure;
        assert v(0) = "ab" and v(1) = "cd" and ac(1) = "cd" report "v" severity failure;
        assert vv(0) & vv(1) = "011Z" report "vv" severity failure;
        assert sb(0) & sb(1) = "011Z" report "sb" severity failure;
        v3 := ("10", "0X");
        assert v3(0) & v3(1) = "100X" report "v3" severity failure;
        v3(1) := "01";
        assert v3(0) & v3(1) = "1001" report "v3 element write" severity failure;
        assert v3(1)(2) = '1' report "v3 character" severity failure;
        -- A statically indexed element of a constant of '0'/'1' strings.
        assert b(1) = "10" and b(0) = "01" report "b static" severity failure;
        assert s = "10" report "b initial value" severity failure;
        assert b(1) & b(0) = "1001" report "b concatenation" severity failure;
        assert same(b(1)) = "10" report "b actual" severity failure;
        assert character'pos(b(1)(1)) = 49 report "b character" severity failure;
        assert ab(1) = "10" and ab(0) = "01" report "ab architecture" severity failure;
        assert pc(1) = "10" and pc(0) = "01" report "pc package" severity failure;
        assert cw(1) = ('1', '0') and cw(0)(2) = '1' report "cw chars" severity failure;
        assert ca(1) = ('1', '0') and abc'pos(ca(1)(1)) = 2 report "ca enumeration" severity failure;
        assert rp(0) = rs and rp(1) = rv and rp(0) = ('1', '0') report "rp equality" severity failure;
        assert rbit'pos(rp(0)(1)) = 0 and rbit'pos(rp(1)(1)) = 1 report "rp element" severity failure;
        assert tp(0) = ('1', '0') and tp(1) = ('0', 'Z') report "tp equality" severity failure;
        assert tbit'pos(tp(1)(2)) = 2 and tbit'pos(tp(0)(1)) = 1 report "tp element" severity failure;
        report "R " & rbit'image(rp(0)(1)) & rbit'image(rp(1)(1)) & " " & tbit'image(tp(1)(2))
            & boolean'image(rp(0) = rs) & boolean'image(tp(1) = ('0', 'Z'));
        report "W " & w(1)(2) & v(1)(2) & v(0) & " " & ac(1)
            & " vv=" & vv(0) & vv(1) & " v3=" & v3(0) & v3(1);
        report "B " & b(1) & b(0) & " " & ab(1) & " " & pc(1) & " " & s;
        report "PASS";
        wait;
    end process;
end architecture;
