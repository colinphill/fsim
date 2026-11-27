-- fsim: top=vhdl_access_part_writes_20261126(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1 with 8.3, 8.4 and 8.5: a variable assignment
-- writes an element, a slice or a record element, at any depth, of an
-- object an access value designates (an implicit dereference of the prefix,
-- 8.1, or an explicit `.all`), with constant and run-time indices and slice
-- bounds, of constrained array and record types. Expected values verified
-- on Vivado xsim 2025.2.1.
package vhdl_access_part_writes_20261126_types is
    type a4 is array (0 to 3) of integer;
    type pa4 is access a4;
    type r3 is record
        f : integer;
        arr : a4;
    end record;
    type pr3 is access r3;
    type pbs is access bit_vector(3 downto 0);
    type rarr is record
        a : bit_vector(3 downto 0);
        b : integer;
    end record;
    type prarr is access rarr;
    type rec is record
        f : integer;
        g : integer;
    end record;
    type arr_rec is array (0 to 1) of rec;
    type parr_rec is access arr_rec;
    type m2 is array (0 to 1, 0 to 2) of integer;
    type pm2 is access m2;
end package;

use work.vhdl_access_part_writes_20261126_types.all;

entity vhdl_access_part_writes_20261126 is
end entity;

architecture sim of vhdl_access_part_writes_20261126 is
begin
    test : process
        variable p : pa4 := new a4'(1, 2, 3, 4);
        variable r : pr3 := new r3'(9, (5, 6, 7, 8));
        -- An allocator with a qualified expression would take the bounds
        -- of its value (9.3.7); the subtype indication gives 3 downto 0.
        variable b : pbs := new bit_vector(3 downto 0);
        variable q : prarr := new rarr'(a => "0000", b => 1);
        variable z : parr_rec := new arr_rec'((1, 2), (3, 4));
        variable m : pm2 := new m2'((1, 2, 3), (4, 5, 6));
        variable i : integer := 1;
        variable j : integer := 1;
    begin
        -- Elements of a constrained array object: run-time and constant
        -- indices (8.4).
        p(i) := 5;
        p(3) := 9;
        assert p.all = (1, 5, 3, 9)
            report "p(i) / p(3) wrote " & to_string(p(0)) & " "
                & to_string(p(1)) & " " & to_string(p(2)) & " "
                & to_string(p(3))
            severity failure;
        -- Slices, through the implicit and the explicit dereference, with
        -- constant and run-time bounds (8.5).
        p(1 to 2) := (7, 8);
        p.all(2 to 3) := (20, 30);
        p.all(0) := 11;
        assert p.all = (11, 7, 20, 30)
            report "static slices wrote " & to_string(p(0)) & " "
                & to_string(p(1)) & " " & to_string(p(2)) & " "
                & to_string(p(3))
            severity failure;
        p(j to j + 1) := (40, 41);
        assert p.all = (11, 40, 41, 30)
            report "run-time slice wrote " & to_string(p(0)) & " "
                & to_string(p(1)) & " " & to_string(p(2)) & " "
                & to_string(p(3))
            severity failure;
        -- Elements and a slice of an array element of a designated record.
        r.arr(1) := 50;
        r.arr(i + 1) := 60;
        assert r.arr = (5, 50, 60, 8) and r.f = 9
            report "r.arr elements wrote " & to_string(r.arr(0)) & " "
                & to_string(r.arr(1)) & " " & to_string(r.arr(2)) & " "
                & to_string(r.arr(3)) & " f " & to_string(r.f)
            severity failure;
        r.arr(2 to 3) := (70, 80);
        assert r.arr = (5, 50, 70, 80) and r.f = 9
            report "r.arr slice wrote " & to_string(r.arr(0)) & " "
                & to_string(r.arr(1)) & " " & to_string(r.arr(2)) & " "
                & to_string(r.arr(3)) & " f " & to_string(r.f)
            severity failure;
        -- An access to a constrained BIT_VECTOR subtype.
        b.all := "1010";
        b(0) := '1';
        b(i + 1) := '1';
        b(3) := '0';
        assert b.all = "0111"
            report "b elements wrote " & to_string(b.all) severity failure;
        b(2 downto 1) := "00";
        assert b.all = "0001"
            report "b slice wrote " & to_string(b.all) severity failure;
        -- Elements and slices of an array element of a designated record.
        q.a(1) := '1';
        q.a(3 downto 2) := "11";
        assert q.a = "1110" and q.b = 1
            report "q.a wrote " & to_string(q.a) & " b " & to_string(q.b)
            severity failure;
        q.a(i - 1) := '1';
        q.a(i + 2) := '0';
        assert q.a = "0111" and q.b = 1
            report "q.a run-time index wrote " & to_string(q.a)
            severity failure;
        -- Record elements of elements of a designated array.
        z(0).f := 7;
        z(i).g := 8;
        assert z(0).f = 7 and z(0).g = 2 and z(1).f = 3 and z(1).g = 8
            report "z(k).e wrote " & to_string(z(0).f) & " "
                & to_string(z(0).g) & " " & to_string(z(1).f) & " "
                & to_string(z(1).g)
            severity failure;
        -- Elements of a two-dimensional designated array.
        m(1, i) := 55;
        m(0, 2) := 66;
        assert m.all = ((1, 2, 66), (4, 55, 6))
            report "m(r, c) wrote " & to_string(m(0, 2)) & " "
                & to_string(m(1, 1))
            severity failure;
        deallocate(p);
        deallocate(r);
        deallocate(b);
        deallocate(q);
        deallocate(z);
        deallocate(m);
        report "PASS";
        wait;
    end process;
end architecture;
