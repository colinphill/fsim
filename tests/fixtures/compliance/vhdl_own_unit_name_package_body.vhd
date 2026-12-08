-- fsim: top=vhdl_own_unit_name_package_body std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.1, 12.3: a package declaration and its body are one
-- declarative region and the body declares no named entity of its own, so
-- the package's name in its body (no use clause makes it visible) denotes
-- the package: VHDL_OWN_UNIT_NAME_BODY_PKG.K is the package's constant.
-- Vivado xsim 2025.2.1 prints PASS; nvc 1.23.1 takes the name for the body
-- and refuses K.
package vhdl_own_unit_name_body_pkg is
  constant k : integer := 3;
  function twice return integer;
end package;

package body vhdl_own_unit_name_body_pkg is
  function twice return integer is
  begin
    return 2 * vhdl_own_unit_name_body_pkg.k;
  end function;
end package body;

use work.vhdl_own_unit_name_body_pkg.all;
entity vhdl_own_unit_name_package_body is
end entity;

architecture sim of vhdl_own_unit_name_package_body is
begin
  process
  begin
    if twice = 6 then
      report "PASS";
    else
      report "FAIL twice=" & integer'image(twice);
    end if;
    wait;
  end process;
end architecture;
