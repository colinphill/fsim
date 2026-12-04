-- fsim: top=be_r5_vhdl_generic_package_object_subtype(x) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.2, 4.9: in a generic package whose generic constant
-- `init` is of the formal generic type t, `variable v : init'subtype` has
-- the fully constrained subtype of the instance's `init` (UNSIGNED(4 downto
-- 0) here). Vivado xsim 2025.2.1 and nvc 1.23.1 PASS.
library ieee;
use ieee.numeric_std.all;
package be_r5_object_subtype_gp is
  generic (type t; init : t; function "+" (l : t; r : integer) return t is <>);
  function bump (n : integer) return t;
end package;

package body be_r5_object_subtype_gp is
  function bump (n : integer) return t is
    variable v : init'subtype := init;
  begin
    v := v + n;
    return v;
  end function;
end package body;

library ieee;
use ieee.numeric_std.all;
package be_r5_object_subtype_p5 is new work.be_r5_object_subtype_gp
  generic map (t => unsigned, init => to_unsigned(1, 5));

library ieee;
use ieee.numeric_std.all;
use work.be_r5_object_subtype_p5.all;
entity be_r5_vhdl_generic_package_object_subtype is
end entity;

architecture x of be_r5_vhdl_generic_package_object_subtype is
begin
  process
    variable us : unsigned(4 downto 0);
  begin
    us := bump(3);
    assert us = to_unsigned(4, 5) report "FAIL " & to_string(us) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
