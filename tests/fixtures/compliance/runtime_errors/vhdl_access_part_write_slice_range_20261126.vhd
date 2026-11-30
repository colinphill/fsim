-- fsim-expect-run: top=vhdl_access_part_write_slice_range_20261126 std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5, 10.6.2.1: the bounds of a slice written through an
-- access value must belong to the index range of the designated object.
-- Vivado xsim 2025.2.1 stops with an out-of-bound slice error.
entity vhdl_access_part_write_slice_range_20261126 is
end entity;

architecture sim of vhdl_access_part_write_slice_range_20261126 is
    type a4 is array (0 to 3) of integer;
    type pa4 is access a4;
begin
    process
        variable p : pa4 := new a4'(1, 2, 3, 4);
        variable j : integer := 0;
    begin
        wait for 1 ns;
        for k in 1 to 3 loop
            j := j + 1;
        end loop;
        p(j to j + 1) := (7, 8);
        report "an out-of-range slice was written" severity failure;
        wait;
    end process;
end architecture;
