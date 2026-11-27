-- fsim: top=e7_user_operator_constant_bounds(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.3, 12.5, 9.4: "+" and "*" declared for COUNT beside its
-- type hide the implicit ones (12.3); in a constant, a range bound, an
-- array index constraint and a generic default, overload resolution
-- selects the explicit function, which is called, never folded as the
-- predefined addition or multiplication of COUNT's base type. Values
-- verified on Vivado xsim 2025.2.1.
package e7_bound_ops is
    type count is range 0 to 1000;
    function "+" (l, r : count) return count;
    function "*" (l, r : count) return count;
end package;

package body e7_bound_ops is
    function "+" (l, r : count) return count is
    begin
        return count(integer(l) + integer(r) + 10);
    end function;
    function "*" (l, r : count) return count is
    begin
        return count(integer(l) * integer(r) + 1);
    end function;
end package body;

use work.e7_bound_ops.all;

entity e7_user_operator_constant_bounds is
    generic (g : count := 1 + 2);
end entity;

architecture test of e7_user_operator_constant_bounds is
    constant c : count := 3 + 10;
    constant m : count := 2 * 3;
    type counted is array (count range 1 to m) of bit;
    signal v : bit_vector(1 to integer(count'(1) + 1));
begin
    process
        variable a : counted;
    begin
        report "c=" & integer'image(integer(c)) & " m=" & integer'image(integer(m))
            & " g=" & integer'image(integer(g)) & " len=" & integer'image(v'length)
            & " arr=" & integer'image(a'length);
        assert c = 23 report "c folded as predefined +" severity failure;
        assert m = 7 report "m folded as predefined *" severity failure;
        assert g = 13 report "generic default folded as predefined +" severity failure;
        assert v'length = 12 report "bound folded as predefined +" severity failure;
        assert a'length = 7 report "index range folded as predefined *" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
