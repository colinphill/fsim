-- fsim: top=k2_formal_package_types(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.5, 6.5.7.2, 4.9: in an instance of a generic package
-- whose formal generic package is associated with an actual instance, a
-- type, subtype or constant of the formal package denotes the actual
-- instance's copy of it. Calls of the instance's subprograms therefore take
-- and return the actual's types: with a design-unit actual, with a local
-- actual, and in IEEE.FLOAT_PKG (whose formal FIXED_PKG is IEEE.FIXED_PKG,
-- G.4).
package k2_fp_base is
    generic (n : integer);
    type level is range 0 to 100;
    constant base : level := level(n);
    function bump (x : level) return level;
end package;

package body k2_fp_base is
    function bump (x : level) return level is
    begin
        return x + base;
    end function;
end package body;

package k2_fp_user is
    generic (package fp is new work.k2_fp_base generic map (<>));
    use fp.all;
    function make (x : integer) return level;
    function twice (x : level) return level;
end package;

package body k2_fp_user is
    function make (x : integer) return level is
    begin
        return level(x) + base;
    end function;

    function twice (x : level) return level is
    begin
        return bump(bump(x));
    end function;
end package body;

package k2_fp_actual is new work.k2_fp_base generic map (n => 3);
package k2_fp_instance is new work.k2_fp_user generic map (fp => work.k2_fp_actual);

library ieee;
use ieee.float_pkg.all;
use ieee.fixed_pkg.all;
-- The predefined "=" of each LEVEL is declared in its package (5.2.6):
-- visible here through a use clause (12.4). The two LEVEL types are
-- homographs, so neither is directly visible; they are named by expanded
-- names.
use work.k2_fp_actual.all;

entity k2_formal_package_types is
end entity;

architecture a of k2_formal_package_types is
    package local_actual is new work.k2_fp_base generic map (n => 5);
    use local_actual.all;
    package local_instance is new work.k2_fp_user generic map (fp => local_actual);
begin
    process is
        variable unit_level : work.k2_fp_actual.level;
        variable local_level : local_actual.level;
        subtype ufixed7 is ufixed (3 downto -3);
        variable f : float32;
        variable u : ufixed7;
    begin
        unit_level := work.k2_fp_instance.make(1);
        assert unit_level = 4 report "design-unit actual: make" severity failure;
        unit_level := work.k2_fp_instance.twice(unit_level);
        assert unit_level = 10 report "design-unit actual: twice" severity failure;
        local_level := local_instance.make(1);
        assert local_level = 6 report "local actual: make" severity failure;
        local_level := local_instance.twice(local_level);
        assert local_level = 16 report "local actual: twice" severity failure;
        f := to_float(2.5);
        u := to_ufixed(f, u'high, u'low);
        assert to_real(u) = 2.5 report "float_pkg: to_ufixed" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
