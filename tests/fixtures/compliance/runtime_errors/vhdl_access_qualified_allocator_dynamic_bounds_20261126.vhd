-- fsim-expect-run: top=vhdl_access_qualified_allocator_dynamic_bounds_20261126 std=2008
-- fsim-expect-text: does not satisfy its access subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.5, 9.3.7, 5.4.1, 5.3.2.2: `new SD'(v)` creates an
-- object with the index range of SD, here N - 1 downto 0 with N a
-- parameter whose actual is a variable, so the range is known only when
-- the allocator is evaluated. Into the unconstrained UAP the object keeps
-- 3 downto 0 (G); into AP, whose designated subtype is BIT_VECTOR(3 downto
-- 0), the access value with N = 4 belongs to AP and the one with N = 5
-- does not: an error when that allocator runs. Expected values from the
-- LRM; Vivado xsim 2025.2.1 rejects the design at elaboration (xelab VRFC
-- 10-666 for the N = 5 call, although N is a variable), so it was not
-- confirmed there.
entity vhdl_access_qualified_allocator_dynamic_bounds_20261126 is
end entity;

architecture test of vhdl_access_qualified_allocator_dynamic_bounds_20261126 is
    type ap is access bit_vector(3 downto 0);
    type uap is access bit_vector;
    function f(n : natural; v : bit_vector) return ap is
        subtype sd is bit_vector(n - 1 downto 0);
    begin
        return new sd'(v);
    end function;
    function g(n : natural; v : bit_vector) return uap is
        subtype sd is bit_vector(n - 1 downto 0);
    begin
        return new sd'(v);
    end function;
begin
    process
        variable p : ap;
        variable u : uap;
        variable n : natural := 4;
        variable v4 : bit_vector(3 downto 0) := "1010";
    begin
        u := g(n, "0110");
        assert u.all'left = 3 and u.all'right = 0 and u(1) = '1'
            severity failure;
        p := f(n, v4);
        assert p.all'left = 3 and p(3) = '1' and p(0) = '0'
            severity failure;
        wait for 1 ns;
        n := 5;
        p := f(n, v4);
        report "PASS";
        wait;
    end process;
end architecture;
