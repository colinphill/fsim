-- SPDX-License-Identifier: Apache-2.0
-- fsim: top=k4_interface_type_classes(a) std=2019
-- Array and access interface types (IEEE 1076-2019 6.5.3, 5.8.8, 5.8.9):
-- the index, element and designated parts of a classified generic type are
-- typed in the template; an instance binds them to the actual's parts.
package k4_vector_ops is
    generic (type vec is array (natural range <>) of type is (<>));
    function count_equal (v : vec; x : vec'element) return natural;
    function smaller (l, r : vec) return boolean;
    function joined (l, r : vec) return vec;
end package;

package body k4_vector_ops is
    function count_equal (v : vec; x : vec'element) return natural is
        variable n : natural := 0;
    begin
        for i in v'range loop
            if v(i) = x then
                n := n + 1;
            end if;
        end loop;
        return n;
    end function;

    function smaller (l, r : vec) return boolean is
    begin
        return l < r;
    end function;

    function joined (l, r : vec) return vec is
    begin
        return l & r;
    end function;
end package body;

package k4_pointer_ops is
    generic (type item is private; type ptr is access item);
    -- An interface constant is never of an access type, a formal access
    -- type included (IEEE 1076-2019 6.5.2): the formal is a variable of an
    -- impure function (4.2.2.1).
    impure function get (variable p : in ptr) return item;
end package;

package body k4_pointer_ops is
    impure function get (variable p : in ptr) return item is
    begin
        return p.all;
    end function;
end package body;

package k4_pointer_types is
    type int_ptr is access integer;
end package;

use work.k4_pointer_types.all;

entity k4_interface_type_classes is
end entity;

architecture a of k4_interface_type_classes is
    package ints is new work.k4_vector_ops generic map (vec => integer_vector);
    package ptrs is new work.k4_pointer_ops generic map (item => integer, ptr => int_ptr);
begin
    process
        constant v : integer_vector(0 to 3) := (1, 2, 1, 3);
        constant l : integer_vector(0 to 1) := (1, 2);
        constant r : integer_vector(0 to 1) := (3, 4);
        variable p : int_ptr;
    begin
        assert ints.count_equal(v, 1) = 2 report "count_equal" severity failure;
        assert ints.smaller((1, 2), (1, 3)) report "smaller" severity failure;
        assert not ints.smaller((1, 3), (1, 2)) report "not smaller" severity failure;
        -- Lexicographic order from the leftmost element, a proper prefix
        -- being the lesser (IEEE 1076-2019 9.2.3).
        assert ints.smaller((1, 5), (0 => 2)) report "smaller first element" severity failure;
        assert not ints.smaller((0 => 2), (1, 5)) report "not smaller first element" severity failure;
        assert not ints.smaller((1, 2, 0), (1, 2)) report "prefix is lesser" severity failure;
        assert ints.smaller((1, 2), (1, 2, 0)) report "proper prefix" severity failure;
        assert ints.joined(l, r) = (1, 2, 3, 4) report "joined" severity failure;
        assert ints.joined((1, 2), (3, 4)) = (1, 2, 3, 4) report "joined aggregates" severity failure;
        p := new integer'(42);
        assert ptrs.get(p) = 42 report "get" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
