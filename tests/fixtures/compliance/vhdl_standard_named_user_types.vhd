-- fsim: top=vhdl_standard_named_user_types(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 12.3, 6.4.2.3, 16.3: a type a design declares with the
-- simple name of a STD.STANDARD type (NATURAL, REAL, CHARACTER, TIME) is
-- that design type wherever a name denotes it, never the predefined one: a
-- record element of it starts at its own leftmost value (6.4.2.3), and a
-- constant or generic of it holds its own values. A signal, a record element
-- and an array element of the design NATURAL or REAL start at that type's
-- leftmost value, not at the predefined type's, and the image of a value
-- of the design REAL or TIME (integer types, 5.2.3) is an integer literal
-- (16.2.2), not a floating or physical one.
-- Verified on Vivado xsim 2025.2.1: every check passes.
package vhdl_standard_named_user_types_pkg is
    type natural is range 5 to 10;
    type real is range 20 to 30;
    type character is (cx, cy, cz);
    type time is range 0 to 100;
    type rec is record
        a : natural;
        b : real;
        c : character;
        d : time;
    end record;
    type natural_array is array (0 to 1) of natural;
    type real_array is array (0 to 1) of real;
end package;

use work.vhdl_standard_named_user_types_pkg;

entity vhdl_standard_named_user_types is
    generic (
        g : vhdl_standard_named_user_types_pkg.real := 25;
        gc : vhdl_standard_named_user_types_pkg.character
            := vhdl_standard_named_user_types_pkg.cy;
        gt : vhdl_standard_named_user_types_pkg.time := 7
    );
end entity;

architecture t of vhdl_standard_named_user_types is
    signal r : vhdl_standard_named_user_types_pkg.rec;
    signal n : vhdl_standard_named_user_types_pkg.natural;
    signal s : vhdl_standard_named_user_types_pkg.real;
    signal na : vhdl_standard_named_user_types_pkg.natural_array;
    signal ra : vhdl_standard_named_user_types_pkg.real_array;
    constant kr : vhdl_standard_named_user_types_pkg.real := 21;
    constant kc : vhdl_standard_named_user_types_pkg.character
        := vhdl_standard_named_user_types_pkg.cz;
begin
    process
    begin
        assert vhdl_standard_named_user_types_pkg.natural'pos(r.a) = 5
            report "record element of the design NATURAL did not start at 5"
            severity failure;
        assert vhdl_standard_named_user_types_pkg.real'pos(r.b) = 20
            report "record element of the design REAL did not start at 20"
            severity failure;
        assert vhdl_standard_named_user_types_pkg.character'pos(r.c) = 0
            severity failure;
        assert vhdl_standard_named_user_types_pkg.time'pos(r.d) = 0
            severity failure;
        assert vhdl_standard_named_user_types_pkg.real'pos(g) = 25
            severity failure;
        assert vhdl_standard_named_user_types_pkg.character'pos(gc) = 1
            severity failure;
        assert vhdl_standard_named_user_types_pkg.time'pos(gt) = 7
            severity failure;
        assert vhdl_standard_named_user_types_pkg.real'pos(kr) = 21
            severity failure;
        assert vhdl_standard_named_user_types_pkg.character'pos(kc) = 2
            severity failure;
        assert vhdl_standard_named_user_types_pkg.natural'pos(n) = 5
            report "signal of the design NATURAL did not start at 5"
            severity failure;
        assert vhdl_standard_named_user_types_pkg.real'pos(s) = 20
            report "signal of the design REAL did not start at 20"
            severity failure;
        assert vhdl_standard_named_user_types_pkg.natural'pos(na(1)) = 5
            report "array element of the design NATURAL did not start at 5"
            severity failure;
        assert vhdl_standard_named_user_types_pkg.real'pos(ra(0)) = 20
            report "array element of the design REAL did not start at 20"
            severity failure;
        assert vhdl_standard_named_user_types_pkg.real'image(kr) = "21"
            report "image of the design REAL" severity failure;
        assert vhdl_standard_named_user_types_pkg.time'image(gt) = "7"
            report "image of the design TIME" severity failure;
        assert vhdl_standard_named_user_types_pkg.time'image(r.d) = "0"
            report "image of a record element of the design TIME"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
