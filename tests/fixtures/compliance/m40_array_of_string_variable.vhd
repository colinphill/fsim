-- fsim: top=m40_array_of_string_variable(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.1, 9.3.3.3, 8.4: a variable of an array type whose
-- element subtype is the constrained STRING subtype string(1 to 2) takes
-- the positional aggregate ("ab", "cd") as its initial value: each element
-- is a STRING of two characters. Elements are read, written and indexed.
-- Values verified on Vivado xsim 2025.2.1.
entity m40_array_of_string_variable is
end entity;

architecture test of m40_array_of_string_variable is
    type pair_array is array (0 to 1) of string(1 to 2);
begin
    process
        variable v : pair_array := ("ab", "cd");
    begin
        assert v(0) = "ab" report "v(0)" severity failure;
        assert v(1) = "cd" report "v(1)" severity failure;
        assert v(1)(2) = 'd' report "v(1)(2)" severity failure;
        v(1) := "xy";
        assert v(1) & v(0) = "xyab" report "v after write" severity failure;
        v := (v(1), v(0));
        assert v(0) = "xy" and v(1) = "ab" report "v swapped" severity failure;
        report "A " & v(0) & v(1);
        report "PASS";
        wait;
    end process;
end architecture;
