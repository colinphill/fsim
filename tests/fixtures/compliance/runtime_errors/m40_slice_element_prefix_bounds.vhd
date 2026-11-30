-- fsim-expect-run: top=m40_slice_element_prefix_bounds std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4, 8.5: v(j to 3)(i) with j = -1 and i = 2 names the
-- index 2 of the slice, which lies in -1 to 3, but the slice is not null
-- and its left bound -1 does not belong to 0 to 3, the index range of v:
-- an error when the name is evaluated, at run time, after the report
-- "before".
entity m40_slice_element_prefix_bounds is
end entity;

architecture test of m40_slice_element_prefix_bounds is
    type int_array is array (natural range <>) of integer;
    signal start : integer := 0;
begin
    start <= -1 after 1 ns;
    process
        variable v : int_array(0 to 3) := (5, 6, 7, 8);
        variable i : integer := 2;
        variable j : integer;
    begin
        wait for 2 ns;
        j := start;
        report "before";
        report "value " & integer'image(v(j to 3)(i));
        report "after";
        wait;
    end process;
end architecture;
