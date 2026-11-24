-- fsim: top=e3_package_constant_minimum_maximum(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.2.6, 16.3: MINIMUM and MAXIMUM of INTEGER are predefined
-- functions of STD.STANDARD; a package constant initialized with them is
-- evaluated in declaration order (14.4.2.1), and so is a constant of a
-- generic-mapped package (4.9) whose generic takes its default.
package e3_minmax_pkg is
    constant B : natural := 0;
    constant CB : positive := maximum(1, B);
    constant CM : integer := minimum(-3, CB);
end package;

package e3_minmax_generic is
    generic (G_OTHER : natural; G_WIDTH : natural := 0);
    constant C_WIDTH : positive := maximum(1, G_WIDTH);
end package;

package e3_minmax_holder is
    package inst is new work.e3_minmax_generic generic map (G_OTHER => 5);
end package;

use work.e3_minmax_pkg.all;
use work.e3_minmax_holder.all;

entity e3_package_constant_minimum_maximum is
end entity;

architecture test of e3_package_constant_minimum_maximum is
begin
    process
    begin
        if CB = 1 and CM = -3 and inst.C_WIDTH = 1 then
            report "PASS";
        else
            report "FAIL" severity failure;
        end if;
        wait;
    end process;
end architecture;
