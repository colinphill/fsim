-- SPDX-License-Identifier: Apache-2.0
-- fsim: top=f1_aggregate_actual_length(a) std=2019
-- An aggregate actual of an unconstrained array formal (IEEE 1076-2019
-- 4.2.2.2, 9.3.3): every element association whose expression is of the
-- element type is one element of the element subtype (a universal_integer
-- literal converts to the 64-bit INTEGER of VHDL-2019, 5.2.3.1, 9.3.6); an
-- expression of the aggregate's own type is a slice of it (9.3.3.1).
entity f1_aggregate_actual_length is
end entity;

architecture a of f1_aggregate_actual_length is
    type ints is array (natural range <>) of integer;

    function joined (l, r : integer_vector) return integer_vector is
    begin
        return l & r;
    end function;

    function joined_ints (l, r : ints) return ints is
    begin
        return l & r;
    end function;

    function size (v : integer_vector) return natural is
    begin
        return v'length;
    end function;
begin
    process
        variable va : integer_vector(0 to 1) := (1, 2);
        variable x : integer_vector(0 to 3);
        variable y : ints(0 to 3);
    begin
        assert joined((1, 2), (3, 4))'length = 4 report "agg & agg length" severity failure;
        assert joined(va, (3, 4))'length = 4 report "var & agg length" severity failure;
        assert joined((3, 4), va)'length = 4 report "agg & var length" severity failure;
        x := joined((1, 2), (3, 4));
        assert x = (1, 2, 3, 4) report "agg & agg value" severity failure;
        assert size(joined((5, 6), (7, 8, 9))) = 5 report "size of joined" severity failure;
        assert joined(va, (3 => 3, 4 => 4))'length = 4 report "named agg length" severity failure;
        assert size((va, 3)) = 3 report "slice association" severity failure;
        y := joined_ints((10, 20), (30, 40));
        assert y = (10, 20, 30, 40) report "declared array value" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
