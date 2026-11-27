-- fsim: top=k5_user_plus_generic_constant(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 12.5, 9.2.1, 9.4.3, 14.3: an operator is a call of the
-- function overload resolution selects. Two user "+" overloads of COUNT,
-- (COUNT, COUNT) and (COUNT, INTEGER), the first one hiding COUNT's
-- predefined "+" (12.3), appear in constants and in a port subtype that
-- depend on the generics of an entity instantiated twice. Each occurrence
-- applies the overload its operand types select, with each instance's
-- actuals (a globally static call, 9.4.3), never the predefined "+" and
-- never the other overload. Expected values derived from the LRM, not yet
-- confirmed on another simulator:
--   "+"(l, r : COUNT)            = l + r + 100
--   "+"(l : COUNT; r : INTEGER)  = 10 * l + r
--   N = 3, M = 4:  N + N = 106, N + M = 34
--   N = 5, M = 1:  N + N = 110, N + M = 51
package k5_plus_pkg is
    type count is range 0 to 1000;
    function "+" (l, r : count) return count;
    function "+" (l : count; r : integer) return count;
end package;

package body k5_plus_pkg is
    function "+" (l, r : count) return count is
        variable a : integer := count'pos(l);
        variable b : integer := count'pos(r);
    begin
        return count'val(a + b + 100);
    end function;

    function "+" (l : count; r : integer) return count is
        variable a : integer := count'pos(l);
    begin
        return count'val(a * 10 + r);
    end function;
end package body;

use work.k5_plus_pkg.all;

entity k5_plus_child is
    generic (n : count; m : integer; exp_nn : integer; exp_nm : integer);
    port (o : out bit_vector(integer(n + n) - 1 downto 0));
end entity;

architecture a of k5_plus_child is
    constant c_nn : count := n + n;
    constant c_nm : count := n + m;
    signal v : bit_vector(0 to integer(c_nm) - 1);
begin
    o <= (others => '1');
    v <= (others => '0');

    process
    begin
        assert integer(c_nn) = exp_nn
            report "N + N did not apply ""+""(COUNT, COUNT)" severity failure;
        assert integer(c_nm) = exp_nm
            report "N + M did not apply ""+""(COUNT, INTEGER)" severity failure;
        assert o'length = exp_nn
            report "port width N + N did not apply ""+""(COUNT, COUNT)"
            severity failure;
        assert v'length = exp_nm
            report "signal width N + M did not apply ""+""(COUNT, INTEGER)"
            severity failure;
        wait;
    end process;
end architecture;

entity k5_user_plus_generic_constant is
end entity;

architecture test of k5_user_plus_generic_constant is
    signal s1 : bit_vector(105 downto 0);
    signal s2 : bit_vector(109 downto 0);
begin
    u1 : entity work.k5_plus_child
        generic map (n => 3, m => 4, exp_nn => 106, exp_nm => 34)
        port map (o => s1);
    u2 : entity work.k5_plus_child
        generic map (n => 5, m => 1, exp_nn => 110, exp_nm => 51)
        port map (o => s2);

    process
    begin
        wait for 1 ns;
        assert s1 = (s1'range => '1') report "u1 port value" severity failure;
        assert s2 = (s2'range => '1') report "u2 port value" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
