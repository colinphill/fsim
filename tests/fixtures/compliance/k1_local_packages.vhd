-- SPDX-License-Identifier: Apache-2.0
-- fsim: top=k1_local_packages(a) std=2008
-- Package declarations and bodies as declarative items (IEEE 1076-2008 4.7,
-- 4.8): of a package and its body, and of a block statement (11.2). Each is
-- a declaration of its enclosing region with a region of its own, denoted
-- by an expanded name (8.3) or made visible by a use clause (12.4); its body
-- completes its subprograms (4.8). A generic one is an uninstantiated
-- package (4.9), instantiated at library level, in an architecture, and in
-- the block that declares it (the template precedes its instantiation).
-- A use clause of a local package's declarative part applies within that
-- package's region (12.4), one of an enclosing process within the process.
package k1_outer is
    constant base : integer := 3;
    package inner is
        constant c : integer := base + 2;
        function twice(x : integer) return integer;
    end package;
    package gen is
        generic (w : positive := 4);
        constant width : integer := w * 2;
        function scaled(x : integer) return integer;
    end package;
end package;

package body k1_outer is
    package body inner is
        function twice(x : integer) return integer is
        begin
            return 2 * x;
        end function;
    end package body;
    package body gen is
        function scaled(x : integer) return integer is
        begin
            return x * w;
        end function;
    end package body;
end package body;

package k1_g5 is new work.k1_outer.gen generic map (w => 5);

package k1_g4 is new work.k1_outer.gen;

entity k1_local_packages is
end entity;

architecture a of k1_local_packages is
    package g7 is new work.k1_outer.gen generic map (w => 7);
begin
    process
        use work.k1_outer.inner.all;
    begin
        assert c = 5 report "inner constant" severity failure;
        assert twice(c) = 10 report "inner function" severity failure;
        assert work.k1_outer.inner.twice(4) = 8 report "expanded name" severity failure;
        assert work.k1_g5.width = 10 report "library instance constant" severity failure;
        assert work.k1_g5.scaled(3) = 15 report "library instance body" severity failure;
        assert work.k1_g4.width = 8 report "default generic" severity failure;
        assert g7.width = 14 report "local instance constant" severity failure;
        assert g7.scaled(2) = 14 report "local instance body" severity failure;
        wait;
    end process;

    b : block
        package counter is
            generic (step : integer);
            constant first : integer := step;
            function next_of(x : integer) return integer;
        end package;
        package body counter is
            function next_of(x : integer) return integer is
            begin
                return x + step;
            end function;
        end package body;
        package by3 is new counter generic map (step => 3);
        package plain is
            use work.k1_outer.inner.all;
            constant level : integer := twice(c) - 1;
        end package;
    begin
        process
        begin
            assert by3.first = 3 report "block instance constant" severity failure;
            assert by3.next_of(4) = 7 report "block instance body" severity failure;
            assert plain.level = 9 report "block package" severity failure;
            report "PASS";
            wait;
        end process;
    end block;
end architecture;
