-- fsim: top=m40_string_function_runtime_range(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.1, 5.3.2.2, 8.4, 16.2.3: a function whose return type
-- is the unconstrained STRING returns a value with the index range of the
-- value its return statement gives. Here that is a local variable whose
-- declared range has bounds known only when the declaration is elaborated
-- (n + 1 to n + 3, n + 3 downto n + 1): the result keeps that range, its
-- direction and its elements in order. Values verified on Vivado xsim
-- 2025.2.1.
entity m40_string_function_runtime_range is
end entity;

architecture test of m40_string_function_runtime_range is
    function up(n : integer) return string is
        variable r : string(n + 1 to n + 3) := "xyz";
    begin
        return r;
    end function;
    function down(n : integer) return string is
        variable r : string(n + 3 downto n + 1) := "xyz";
    begin
        return r;
    end function;
begin
    process
        variable n : integer := 4;
    begin
        assert up(n)'left = 5 report "up'left" severity failure;
        assert up(n)'right = 7 report "up'right" severity failure;
        assert up(n)(6) = 'y' report "up(6)" severity failure;
        assert up(n) = "xyz" report "up value" severity failure;
        assert down(n)'left = 7 report "down'left" severity failure;
        assert down(n)'low = 5 report "down'low" severity failure;
        assert not down(n)'ascending report "down'ascending" severity failure;
        assert down(n)(7) = 'x' report "down(7)" severity failure;
        assert down(n) = "xyz" report "down value" severity failure;
        report "A " & integer'image(up(n)'left) & " " & up(n)(6) & " "
            & integer'image(down(n)'left) & down(n);
        report "PASS";
        wait;
    end process;
end architecture;
