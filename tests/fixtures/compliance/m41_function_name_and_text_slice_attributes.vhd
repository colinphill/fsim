-- fsim: top=m41_function_name_and_text_slice_attributes(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.4, 16.2.3, 8.5: the name of a function without
-- actuals is a call, so g'LENGTH and k'LEFT are attributes of the returned
-- value with its own index range; a slice with a bound known only at run
-- time (u(1 to i)) has the slice's range.
-- Values verified on Vivado xsim 2025.2.1.
entity m41_function_name_and_text_slice_attributes is
end entity;

architecture test of m41_function_name_and_text_slice_attributes is
    constant g0 : string := "hello";
    function mk(n : integer) return string is
        variable r : string(5 to 4 + n);
    begin
        for i in r'range loop
            r(i) := character'val(96 + i);
        end loop;
        return r;
    end function;
    function g return string is
    begin
        return g0(2 to 4);
    end function;
    function k return string is
    begin
        return mk(3);
    end function;
begin
    process
        variable n1, n2, n3, n4 : integer;
        variable u : string(1 to 6) := "abcdef";
        variable bv : bit_vector(1 to 6) := "101010";
        variable i : integer := 4;
    begin
        n1 := g'length;
        n2 := g'right;
        n3 := k'left;
        assert n1 = 3 and n2 = 4 report "g" severity failure;
        assert n3 = 5 and k'length = 3 report "k" severity failure;
        assert g = "ell" and k = "efg" report "values" severity failure;
        n1 := u(1 to i)'length;
        n2 := u(2 to i)'left;
        n3 := bv(1 to i)'length;
        n4 := bv(2 to i)'right;
        assert n1 = 4 and n2 = 2 and n3 = 4 and n4 = 4 report "slices" severity failure;
        report "G " & integer'image(g'length) & " " & integer'image(k'left) & " "
            & integer'image(n1) & " " & integer'image(n2);
        report "PASS";
        wait;
    end process;
end architecture;
