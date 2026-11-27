-- fsim: top=e7_user_real_operator_constant(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.4, 12.5, 9.4: "*" (REAL, REAL) declared in a used
-- package and the predefined "*" of REAL from STD.STANDARD are potentially
-- visible homographs; the implicit one is not made directly visible (12.4),
-- so a constant and a generic default of type REAL computed with "*" call
-- the explicit function and are never folded as the predefined
-- multiplication. The operand of a type conversion is typed without a
-- target type (9.3.6): 3.0 * 4.0 has a legal interpretation without an
-- implicit conversion of its literals, the universal_real "*", so that one
-- applies there (n = 12). Values verified on Vivado xsim 2025.2.1.
package e7_real_ops is
    function "*" (l, r : real) return real;
end package;

package body e7_real_ops is
    function "*" (l, r : real) return real is
    begin
        return l + r;
    end function;
end package body;

use work.e7_real_ops.all;

entity e7_user_real_operator_constant is
    generic (g : real := 4.0 * 5.0);
end entity;

architecture test of e7_user_real_operator_constant is
    constant r : real := 1.0 * 2.0;
    constant n : integer := integer(3.0 * 4.0);
    signal v : bit_vector(1 to n);
begin
    process
    begin
        report "r=" & real'image(r) & " g=" & real'image(g)
            & " n=" & integer'image(n) & " len=" & integer'image(v'length);
        assert r = 3.0 report "r folded as predefined *" severity failure;
        assert g = 9.0 report "generic default folded as predefined *" severity failure;
        assert n = 12 report "conversion operand not the universal *" severity failure;
        assert v'length = 12 report "bound not the universal *" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
