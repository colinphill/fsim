-- fsim: top=m39_boolean_vector_reduction_condition(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008/2019 9.2.2, 16.3: the predefined unary logical operators of
-- BOOLEAN_VECTOR are reductions whose result is a BOOLEAN, so `or sv` and
-- `not (and sv)` are BOOLEAN conditions of an assertion (10.3) and of an
-- if statement; the reductions of BIT_VECTOR give a BIT, compared here with
-- '1'. Values verified on Vivado xsim 2025.2.1.
entity m39_boolean_vector_reduction_condition is
end entity;

architecture test of m39_boolean_vector_reduction_condition is
    signal sv : boolean_vector(0 to 3) := (true, false, false, true);
    signal bv : bit_vector(0 to 3) := "1001";
begin
    process
        variable taken : boolean := false;
    begin
        wait for 1 ns;
        assert or sv report "or sv is false" severity failure;
        assert not (and sv) report "and sv is true" severity failure;
        assert not (xor sv) report "xor sv is true" severity failure;
        assert nor (sv(1 to 2)) report "nor of two false is false" severity failure;
        if or sv then
            taken := true;
        end if;
        assert taken report "if or sv not taken" severity failure;
        assert (or bv) = '1' report "or bv" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
