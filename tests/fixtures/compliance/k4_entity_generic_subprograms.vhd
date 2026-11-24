-- fsim: top=k4_entity_generic_subprograms(test) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.6.2, 6.5.7.2: the actual of a formal generic subprogram
-- of an entity or component is decided at the instantiation. Covered: an
-- operator-symbol actual denoting a STANDARD operator ("*"), a predefined
-- function named by its identifier (MINIMUM), a user function and a user
-- procedure, a box default of an operator ("+" is <>: the STANDARD operator
-- of the actual type) and of an identifier (scale is <>: the function visible
-- at the instantiation), and the same through a component instantiation
-- under the default binding (7.3.3).
package k4_entity_generic_ops is
    function twice (x : integer) return integer;
    procedure bump (variable x : inout integer);
end package;

package body k4_entity_generic_ops is
    function twice (x : integer) return integer is
    begin
        return 2 * x;
    end function;

    procedure bump (variable x : inout integer) is
    begin
        x := x + 100;
    end procedure;
end package body;

entity k4_entity_generic_child is
    generic (
        type t;
        function combine (l, r : t) return t;
        function least (l, r : t) return t;
        function "+" (l, r : t) return t is <>;
        function scale (x : t) return t is <>;
        function apply (x : t) return t;
        procedure adjust (variable x : inout t);
        seed : t;
        expected : t
    );
end entity;

architecture rtl of k4_entity_generic_child is
begin
    process
        variable v : t;
    begin
        v := combine(seed, seed);       -- seed * seed
        v := v + seed;                  -- STANDARD "+" (box default)
        v := least(v, scale(v));        -- MINIMUM, scale = the visible one
        v := apply(v);
        adjust(v);
        assert v = expected report "generic subprogram actuals" severity failure;
        wait;
    end process;
end architecture;

use work.k4_entity_generic_ops.all;

entity k4_entity_generic_subprograms is
end entity;

architecture test of k4_entity_generic_subprograms is
    function scale (x : integer) return integer is
    begin
        return x + 1;
    end function;

    component k4_entity_generic_child is
        generic (
            type t;
            function combine (l, r : t) return t;
            function least (l, r : t) return t;
            function "+" (l, r : t) return t is <>;
            function scale (x : t) return t is <>;
            function apply (x : t) return t;
            procedure adjust (variable x : inout t);
            seed : t;
            expected : t
        );
    end component;
begin
    -- 3 * 3 = 9; 9 + 3 = 12; minimum(12, 13) = 12; twice = 24; bump = 124.
    direct : entity work.k4_entity_generic_child
        generic map (t => integer, combine => "*", least => minimum,
            apply => twice, adjust => bump, seed => 3, expected => 124);
    -- 4 * 4 = 16; 16 + 4 = 20; minimum(20, 21) = 20; twice = 40; bump = 140.
    through_component : k4_entity_generic_child
        generic map (t => integer, combine => "*", least => minimum,
            apply => twice, adjust => bump, seed => 4, expected => 140);

    process
    begin
        wait for 1 ns;
        report "PASS";
        wait;
    end process;
end architecture;
