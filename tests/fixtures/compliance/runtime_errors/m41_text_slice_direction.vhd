-- fsim-expect-run: top=m41_text_slice_direction std=2008
-- fsim-expect-text: VHDL slice direction differs from the direction of the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5: a slice that is not a null slice has the direction
-- of its prefix's index range. l.all is "abcdef" with the ascending range
-- 1 to 6; l(i downto 2) with i = 4 is not null and descending: an error
-- when the name is evaluated, at run time (after the process's first wait
-- statement, owner rule V69 B), after the report "before". Vivado xsim
-- 2025.2.1 reports the same error (VRFC 10-1378) before the run.
use std.textio.all;

entity m41_text_slice_direction is
end entity;

architecture test of m41_text_slice_direction is
begin
    process
        variable l : line;
        variable i : integer := 4;
        variable s : string(1 to 3);
    begin
        wait for 1 ns;
        l := new string'("abcdef");
        s := l(2 to i);
        assert s = "bcd" report "ascending slice" severity failure;
        report "before";
        s := l(i downto 2);
        report "after " & s;
        wait;
    end process;
end architecture;
