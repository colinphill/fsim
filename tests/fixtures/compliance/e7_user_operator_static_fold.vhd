-- fsim: top=e7_user_operator_static_fold(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.4, 12.5, 9.3.6: "*" (REAL, REAL) and "*" (TIME, REAL)
-- declared in a used package and the predefined "*" of REAL and TIME from
-- STD.STANDARD are potentially visible homographs; the implicit ones are
-- not made directly visible (12.4), so x * y of two REAL constants and
-- 2 ns * 1.5 call the explicit functions. The constants computed with them
-- (n = INTEGER(7.0), d = 5 ns) and the array bounds written with those
-- constants take the functions' results, never the predefined
-- multiplication (12, 3 ns). Values verified on Vivado xsim 2025.2.1.
package e7_static_fold_ops is
    function "*" (l, r : real) return real;
    function "*" (l : time; r : real) return time;
end package;

package body e7_static_fold_ops is
    function "*" (l, r : real) return real is
    begin
        return l + r;
    end function;
    function "*" (l : time; r : real) return time is
    begin
        return 5 ns;
    end function;
end package body;

use work.e7_static_fold_ops.all;

entity e7_user_operator_static_fold is
end entity;

architecture test of e7_user_operator_static_fold is
    constant x : real := 3.0;
    constant y : real := 4.0;
    constant n : integer := integer(x * y);
    signal v : bit_vector(1 to n);
    constant d : time := 2 ns * 1.5;
    constant m : integer := d / 1 ns;
    signal w : bit_vector(1 to m);
begin
    process
    begin
        report "n=" & integer'image(n) & " len=" & integer'image(v'length)
            & " d=" & time'image(d) & " m=" & integer'image(m)
            & " wlen=" & integer'image(w'length);
        assert n = 7 report "x * y folded as predefined *" severity failure;
        assert v'length = 7 report "bound folded as predefined *" severity failure;
        assert d = 5 ns report "2 ns * 1.5 folded as predefined *" severity failure;
        assert m = 5 and w'length = 5 report "physical bound folded as predefined *" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
