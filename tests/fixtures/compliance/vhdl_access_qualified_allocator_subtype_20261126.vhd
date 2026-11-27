-- fsim: top=vhdl_access_qualified_allocator_subtype_20261126(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.5, 9.3.7: the qualified expression of an allocator
-- converts its operand to the subtype its type mark denotes, so `new
-- S30'("1010")` with S30 = BIT_VECTOR(3 downto 0) creates an object of
-- bounds 3 downto 0, whether the designated subtype is constrained or not;
-- an unconstrained type mark leaves the value's own bounds (NATURAL'LEFT
-- upward for a string literal, 9.3.2). The type of an allocator is the one
-- its context gives it (9.3.7): a function result of one of two access
-- types designating BIT_VECTOR. Expected values from the LRM; also run on
-- Vivado xsim 2025.2.1 (prints PASS).
entity vhdl_access_qualified_allocator_subtype_20261126 is
end entity;

architecture test of vhdl_access_qualified_allocator_subtype_20261126 is
    type uap is access bit_vector;
    type ap is access bit_vector(3 downto 0);
    subtype s30 is bit_vector(3 downto 0);
    type bv is array (natural range <>) of bit;
    subtype b30 is bv(3 downto 0);
    type bvp is access bv;
    function f return uap is
    begin
        return new bit_vector'("1010");
    end function;
    function g return ap is
    begin
        return new s30'("0110");
    end function;
begin
    process
        variable c : ap := new s30'("1010");
        variable u : uap := new s30'("1010");
        variable n : uap := new bit_vector'("1010");
        variable b : bvp := new b30'("1100");
        variable v : s30 := "1100";
        variable w : uap;
        variable x : ap;
    begin
        assert c.all'left = 3 and c.all'right = 0 and c(3) = '1'
            and c(0) = '0' severity failure;
        assert u.all'left = 3 and u.all'right = 0 and u(3) = '1'
            and u(0) = '0' severity failure;
        assert n.all'left = 0 and n.all'right = 3 and n(0) = '1'
            and n(3) = '0' severity failure;
        assert b.all'left = 3 and b.all'right = 0 and b(3) = '1'
            and b(0) = '0' severity failure;
        w := new s30'(v);
        assert w.all'left = 3 and w(3) = '1' and w(0) = '0'
            severity failure;
        w := f;
        assert w.all'left = 0 and w.all'right = 3 and w(0) = '1'
            severity failure;
        x := g;
        assert x.all'left = 3 and x(3) = '0' and x(0) = '0' and x(1) = '1'
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
