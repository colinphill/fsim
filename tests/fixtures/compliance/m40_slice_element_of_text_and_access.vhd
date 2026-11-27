-- fsim: top=m40_slice_element_of_text_and_access(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4, 8.5: a slice name denotes the elements of its prefix
-- whose indices lie in its discrete range, with that range as its index
-- range, so `p(a to b)(i)` is the element p(i) of the object the prefix
-- denotes when i lies in a to b. Here the prefix is the object an access
-- value of an unconstrained array type designates (8.3), a STRING variable,
-- a STRING constant and the STRING a STD.TEXTIO.LINE designates (16.4),
-- with static and run-time slice bounds and indices, read and written.
-- Values verified on Vivado xsim 2025.2.1.
use std.textio.all;

entity m40_slice_element_of_text_and_access is
end entity;

architecture test of m40_slice_element_of_text_and_access is
    type int_array is array (natural range <>) of integer;
    type int_array_ptr is access int_array;
begin
    process
        variable u : int_array_ptr := new int_array'(-10, -20, -30, -40);
        variable l : line := new string'("hello");
        variable s : string(1 to 5) := "hello";
        constant c : string := "world";
        variable i : integer := 2;
    begin
        assert u(1 to i)(i) = -30 report "u(1 to i)(i)" severity failure;
        assert u(1 to 3)(i + 1) = -40 report "u(1 to 3)(i+1)" severity failure;
        assert u.all(i to 3)(i) = -30 report "u.all(i to 3)(i)" severity failure;
        u(i to 3)(3) := 99;
        assert u(3) = 99 report "u(i to 3)(3) := 99" severity failure;
        assert s(2 to 4)(3) = 'l' report "s(2 to 4)(3)" severity failure;
        assert s(2 to i + 2)(i + 1) = 'l' report "s(2 to i+2)(i+1)"
            severity failure;
        assert c(2 to 4)(3) = 'r' report "c(2 to 4)(3)" severity failure;
        assert c(2 to i + 2)(i + 1) = 'r' report "c(2 to i+2)(i+1)"
            severity failure;
        assert l(2 to 4)(3) = 'l' report "l(2 to 4)(3)" severity failure;
        assert l(2 to i + 2)(i + 1) = 'l' report "l(2 to i+2)(i+1)"
            severity failure;
        assert l.all(2 to 4)(3) = 'l' report "l.all(2 to 4)(3)"
            severity failure;
        report "A " & integer'image(u(1 to i)(i)) & " "
            & character'image(s(2 to i + 2)(i + 1)) & " "
            & character'image(l(2 to 4)(3));
        report "PASS";
        wait;
    end process;
end architecture;
