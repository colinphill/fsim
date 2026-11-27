-- fsim-expect-run: top=m40_string_slice_bounds std=2008
-- fsim-expect-text: VHDL slice bounds lie outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5: it is an error if a bound of the discrete range of a
-- slice that is not null does not belong to the index range of its prefix.
-- s(j to j + 1) with j = 0 is not null, and its left bound 0 lies outside
-- 1 to 5, the index range of the STRING variable s: an error when the name
-- is evaluated, at run time, after the report "before".
entity m40_string_slice_bounds is
end entity;

architecture test of m40_string_slice_bounds is
    signal start : integer := 1;
begin
    start <= 0 after 1 ns;
    process
        variable s : string(1 to 5) := "hello";
        variable j : integer;
    begin
        wait for 2 ns;
        j := start;
        report "before";
        report "value " & s(j to j + 1);
        report "after";
        wait;
    end process;
end architecture;
