-- fsim: top=m41_line_designated_object_bounds(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.7, 9.3.5, 5.3.2.2, 16.4: an allocator creates an
-- object with the bounds of its qualified expression or subtype
-- indication; a LINE value designates that object, so 'LEFT, 'RIGHT,
-- 'HIGH, 'ASCENDING and indexing of the designated STRING use its own
-- index range, through procedure formals and function results too.
-- Values verified on Vivado xsim 2025.2.1.
use std.textio.all;

entity m41_line_designated_object_bounds is
end entity;

architecture test of m41_line_designated_object_bounds is
    function mk(n : integer) return string is
        variable r : string(5 to 4 + n);
    begin
        for i in r'range loop
            r(i) := character'val(96 + i);
        end loop;
        return r;
    end function;

    procedure p(l : inout line; s : string) is
    begin
        l := new string'(s);
    end procedure;

    procedure q(l : inout line; left : out integer; ascending : out boolean) is
    begin
        left := l'left;
        ascending := l'ascending;
    end procedure;

    function f(n : integer) return line is
        variable r : line;
    begin
        r := new string'(mk(n));
        assert r'left = 5 report "f local left" severity failure;
        return r;
    end function;
begin
    process
        variable l : line;
        variable n : integer := 3;
        variable s : string(9 downto 7) := "xyz";
        variable left : integer;
        variable ascending : boolean;
        variable count : integer := 0;
    begin
        l := new string'(mk(n));
        assert l'left = 5 and l'right = 7 report "mk bounds" severity failure;
        assert l(6) = 'f' report "mk element" severity failure;
        p(l, s);
        assert l'left = 9 and not l'ascending report "p bounds" severity failure;
        assert l(8) = 'y' report "p element" severity failure;
        q(l, left, ascending);
        assert left = 9 and not ascending report "q bounds" severity failure;
        l := f(n);
        assert l'left = 5 and l'right = 7 report "f bounds" severity failure;
        l := new string(4 downto 1);
        assert l'left = 4 and not l'ascending report "range bounds" severity failure;
        l := new string'(s(8 downto 7));
        assert l'left = 8 and not l'ascending and l'high = 8
            report "slice bounds" severity failure;
        for i in l'range loop
            count := count + 1;
            assert (i = 8 and l(i) = 'y') or (i = 7 and l(i) = 'z')
                report "slice element" severity failure;
        end loop;
        assert count = 2 report "slice count" severity failure;
        assert l.all = "yz" and l(8 downto 8) = "y" report "slice value" severity failure;
        report "L " & integer'image(l'left) & " " & l.all;
        report "PASS";
        wait;
    end process;
end architecture;
