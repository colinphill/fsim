-- fsim-expect-run: top=m40_access_slice_element_bounds std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5: it is an error if a bound of the discrete range of a
-- slice that is not null does not belong to the index range of its prefix.
-- u(j to j + 1)(0) with j = -1 names an index (0) of the slice, but the
-- slice's left bound -1 lies outside 0 to 3, the index range of the object
-- the access value designates (8.3): an error when the name is evaluated,
-- at run time, after the report "before".
entity m40_access_slice_element_bounds is
end entity;

architecture test of m40_access_slice_element_bounds is
    type int_array is array (natural range <>) of integer;
    type int_array_ptr is access int_array;
    signal start : integer := 0;
begin
    start <= -1 after 1 ns;
    process
        variable u : int_array_ptr := new int_array'(10, 20, 30, 40);
        variable j : integer;
    begin
        wait for 2 ns;
        j := start;
        report "before";
        report "value " & integer'image(u(j to j + 1)(0));
        report "after";
        wait;
    end process;
end architecture;
