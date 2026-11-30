-- fsim: top=e7_user_operator_index_fold(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.3, 12.5, 9.2.5, 9.2.6: "+" and "-" declared with the
-- integer type MYINT (binary and unary) are homographs of its implicitly
-- declared operations and hide them (12.3), so c + 4, c - 9, -c and +k call
-- the declared (impure) functions. An index written with them selects the
-- element the functions return (1, 7, 3, 5), never the one the predefined
-- operation would give (9, -4, -3, 9: outside the index range 0 to 7), and
-- no index check before the run may fold them as the predefined operations
-- (9.4.3, 8.4). Values verified on Vivado xsim 2025.2.1.
package e7_index_fold_ops is
    type myint is range -100 to 100;
    impure function "+" (a, b : myint) return myint;
    impure function "-" (a, b : myint) return myint;
    impure function "-" (a : myint) return myint;
    impure function "+" (a : myint) return myint;
end package;

package body e7_index_fold_ops is
    impure function "+" (a, b : myint) return myint is
    begin
        return myint'val(myint'pos(a) - myint'pos(b));
    end function;
    impure function "-" (a, b : myint) return myint is
    begin
        return myint'val(myint'pos(b) - myint'pos(a) + 3);
    end function;
    impure function "-" (a : myint) return myint is
    begin
        return a;
    end function;
    impure function "+" (a : myint) return myint is
    begin
        return myint'val(myint'pos(a) - 4);
    end function;
end package body;

use work.e7_index_fold_ops.all;

entity e7_user_operator_index_fold is
end entity;

architecture test of e7_user_operator_index_fold is
    type arr is array (myint range 0 to 7) of integer;
    constant c : myint := 5;
    constant k : myint := 9;
    constant m : myint := 3;
    signal s : arr := (others => 0);
begin
    process
    begin
        s(c + 4) <= 11;
        s(c - 9) <= 22;
        s(-m) <= 33;
        s(+k) <= 44;
        wait for 1 ns;
        report "s=" & integer'image(s(1)) & " " & integer'image(s(7))
            & " " & integer'image(s(3)) & " " & integer'image(s(5));
        assert s(1) = 11 and s(7) = 22 and s(3) = 33 and s(5) = 44
            report "an index with a declared operator was folded as predefined"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
