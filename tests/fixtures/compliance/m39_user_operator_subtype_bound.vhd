-- fsim: top=m39_user_operator_subtype_bound(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.5, 9.2.1, 9.3.6, 5.2.3: in `subtype b1 is count range 0
-- to c * 2` the "*" (count, count) declared in the used package is the only
-- "*" of COUNT operands, so the bound is the value of that function call:
-- 23 * 2 + 1 = 47. The function body converts between the integer types
-- COUNT and INTEGER (closely related, 9.3.6), so evaluating the bound runs
-- those conversions and the qualified expression COUNT'(...) (9.3.5).
-- b2 uses a named function, twice(23) = 23 * 2 + 3 = 49. A signal sized by
-- b1'high has 48 elements. Values verified on Vivado xsim 2025.2.1.
package m39_count_ops is
    type count is range 0 to 1000;
    function "*" (l, r : count) return count;
    function twice (l : count) return count;
end package;

package body m39_count_ops is
    function "*" (l, r : count) return count is
        variable t : integer;
    begin
        t := integer(l) * integer(r);
        return count'(count(t + 1));
    end function;
    function twice (l : count) return count is
    begin
        return count(integer(l) * 2 + 3);
    end function;
end package body;

use work.m39_count_ops.all;

entity m39_user_operator_subtype_bound is
end entity;

architecture test of m39_user_operator_subtype_bound is
    constant c : count := 23;
    subtype b1 is count range 0 to c * 2;
    subtype b2 is count range 0 to twice(c);
    constant k : count := c * 2;
    signal v : bit_vector(0 to integer(b1'high)) := (others => '0');
begin
    process
        variable x : b1 := 5;
    begin
        report "b1'high=" & count'image(b1'high) & " b2'high=" & count'image(b2'high)
            & " k=" & count'image(k) & " v'length=" & integer'image(v'length)
            & " x=" & count'image(x);
        assert b1'high = 47 report "b1'high is not the user * value" severity failure;
        assert b2'high = 49 report "b2'high is not twice(c)" severity failure;
        assert integer(b1'high) = 47 report "integer(b1'high)" severity failure;
        assert k = 47 report "k is not the user * value" severity failure;
        assert v'length = 48 report "v'length" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
