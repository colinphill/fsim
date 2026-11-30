-- fsim: top=vhdl_access_subtype_satisfied(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.4.1, 5.3.2.2, 9.3.7: an access value belongs to an access
-- subtype when it is null or its designated object has the subtype's index
-- range; assignments and initial values that satisfy the constraint run.
-- The allocator of fixed_ptr qualifies its range-choice aggregate with the
-- constrained subtype bv4, so the aggregate is 3 downto 0 (9.3.3.3 i));
-- qualified by bit_vector it would be 0 to 3 and not belong to the
-- designated subtype (9.3.7). Expected values from the LRM; also run on
-- Vivado xsim 2025.2.1 (prints PASS).
entity vhdl_access_subtype_satisfied is
end entity;

architecture test of vhdl_access_subtype_satisfied is
    type ptr is access bit_vector;
    subtype ptr4 is ptr(3 downto 0);
    subtype ptr4a is ptr(0 to 3);
    type fixed_ptr is access bit_vector(3 downto 0);
    subtype bv4 is bit_vector(3 downto 0);
begin
    process
        variable p : ptr4;
        variable a : ptr4a := new bit_vector'("1010");
        variable q : ptr := new bit_vector(3 downto 0);
        variable n : ptr4 := null;
        variable f : fixed_ptr;
    begin
        assert p = null and n = null severity failure;
        q.all := "0110";
        p := q;
        assert p.all = "0110" and p'left = 3 and p.all'right = 0 severity failure;
        p := new bit_vector(3 downto 0);
        p.all := "1111";
        assert p.all = "1111" and p'right = 0 severity failure;
        p := null;
        assert p = null severity failure;
        assert a.all = "1010" and a'left = 0 severity failure;
        f := new bv4'(3 downto 0 => '1');
        assert f.all = "1111" severity failure;
        f := new bit_vector(3 downto 0);
        assert f.all = "0000" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
