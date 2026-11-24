-- fsim: top=e3_user_operator_fold(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 12.5, 9.4.1: an operator whose overload resolution selects
-- an explicit function ("+" and "<" declared for COUNT in another unit) is a
-- function call, also inside a pure function called with constant actuals;
-- it is never folded as the predefined operation of COUNT's base type.
package e3_counts is
    type count is range 0 to 100;
    function "+" (l, r : count) return count;
    function "<" (l, r : count) return boolean;
end package;

package body e3_counts is
    function "+" (l, r : count) return count is
    begin
        return 7;
    end function;
    function "<" (l, r : count) return boolean is
    begin
        return true;
    end function;
end package body;

use work.e3_counts.all;

entity e3_user_operator_fold is
end entity;

architecture test of e3_user_operator_fold is
    function sum (l, r : count) return count is
    begin
        return l + r;
    end function;
    function less (l, r : count) return boolean is
    begin
        return l < r;
    end function;
begin
    process
        variable c : count;
    begin
        c := sum(1, 2);
        assert c = 7 report "sum folded as predefined +" severity failure;
        assert less(2, 1) report "less folded as predefined <" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
