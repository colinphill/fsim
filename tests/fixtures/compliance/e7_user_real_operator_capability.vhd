-- fsim: top=e7_user_real_operator_capability(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.4, 12.5, 9.4: "*" (REAL, REAL) declared in a used
-- package and the predefined "*" of REAL are potentially visible
-- homographs; the implicit one is not made directly visible (12.4), so
-- X * Y of two REAL constants calls the explicit function (here L + R)
-- wherever the expression is written: a real argument of a fixed-point
-- conversion (IEEE 1076-2019 G.3), an operand of the predefined
-- negation and addition, and the bound of a REAL subtype declared in the
-- process, which is evaluated when the declaration is elaborated (14.4.2.1,
-- 5.2.1; its 'HIGH is 7.0). The lowering never folds it as the predefined
-- multiplication (that would give 12.0). Values verified on Vivado xsim
-- 2025.2.1.
package e7_cap_real_ops is
    function "*" (l, r : real) return real;
end package;

package body e7_cap_real_ops is
    function "*" (l, r : real) return real is
    begin
        return l + r;
    end function;
end package body;

library ieee;
use ieee.fixed_pkg.all;
use work.e7_cap_real_ops.all;

entity e7_user_real_operator_capability is
end entity;

architecture test of e7_user_real_operator_capability is
begin
    process
        constant x : real := 3.0;
        constant y : real := 4.0;
        subtype bounded is real range 0.0 to x * y;
        variable q : bounded := 1.0;
        variable s : sfixed(7 downto -3);
        variable u : ufixed(7 downto -3);
    begin
        s := to_sfixed(x * y, 7, -3);
        u := to_ufixed(-(x * y) + 10.0, 7, -3);
        report "s=" & real'image(to_real(s)) & " u=" & real'image(to_real(u))
            & " high=" & real'image(bounded'high) & " q=" & real'image(q);
        assert to_real(s) = 7.0 report "fixed argument folded as predefined *" severity failure;
        assert to_real(u) = 3.0 report "negated operand folded as predefined *" severity failure;
        assert bounded'high = 7.0 report "subtype bound folded as predefined *" severity failure;
        assert bounded'low = 0.0 report "subtype low bound wrong" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
