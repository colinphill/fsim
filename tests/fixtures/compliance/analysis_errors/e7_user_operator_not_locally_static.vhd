-- fsim-expect: FSIM-ELAB-VHDLCASE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.4.2, 10.9: a case choice is a locally static expression.
-- "+" declared for COUNT beside its type hides the implicit one (12.3), so
-- C + 1 is a call of an explicitly declared function, which is not locally
-- static (9.4.2 lists only implicitly defined operations and the operations
-- of the standard packages): the choice is illegal although C + 1 with the
-- predefined "+" would be. Run on Vivado xsim 2025.2.1, which accepts the
-- choice (not conforming to 9.4.2); the expected code is from the LRM.
package e7_ns_ops is
    type count is range 0 to 100;
    function "+" (l, r : count) return count;
end package;

package body e7_ns_ops is
    function "+" (l, r : count) return count is
    begin
        return count(integer(l) + integer(r));
    end function;
end package body;

use work.e7_ns_ops.all;

entity e7_user_operator_not_locally_static is
end entity;

architecture test of e7_user_operator_not_locally_static is
    constant c : count := 1;
begin
    process
        variable v : count := 2;
    begin
        case v is
            when c + 1 => null;
            when others => null;
        end case;
        wait;
    end process;
end architecture;
