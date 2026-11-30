-- fsim: top=m42_runtime_string_others_aggregate(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.3: an aggregate whose only choice is OTHERS takes
-- its index range from its context; as the initial value of a STRING
-- variable whose index range is known only at run time
-- (`string(1 to n)` with a formal n), it has as many elements as that
-- range has values, each the association's CHARACTER value. A null range
-- gives the null string.
-- Values verified on Vivado xsim 2025.2.1.
entity m42_runtime_string_others_aggregate is
end entity;

architecture test of m42_runtime_string_others_aggregate is
    function mk(n : integer) return string is
        variable r : string(1 to n) := (others => '1');
    begin
        return r;
    end function;
    function fill(n : integer; c : character) return string is
        variable r : string(n downto 1) := (others => c);
    begin
        return r;
    end function;
begin
    process
        variable n : integer := 3;
        variable z : integer := 0;
    begin
        assert mk(n) = "111" report "mk" severity failure;
        assert mk(n)'length = 3 report "mk length" severity failure;
        assert fill(n + 1, 'q') = "qqqq" report "fill" severity failure;
        assert mk(z) = "" and mk(z)'length = 0 report "null" severity failure;
        report "M " & mk(n) & " " & fill(2, 'x') & " " & integer'image(mk(z)'length);
        report "PASS";
        wait;
    end process;
end architecture;
