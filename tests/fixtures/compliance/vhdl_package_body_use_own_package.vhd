-- fsim: top=vhdl_package_body_use_own_package(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 12.4, 13.5: a use clause in a package body (in its context
-- clause, as a declarative item or within one of its subprograms) may name
-- the package the body completes. The package declaration is a library unit
-- analyzed before its body, so WORK.P denotes it by selection, and the
-- declarations of P are then also visible by use; they are already visible
-- in the body (12.1, the body extends P's declarative region), so the use
-- clause changes no meaning.
package vhdl_package_body_use_p is
  constant k : integer := 3;
  function g return integer;
  function h return integer;
end package;

use work.vhdl_package_body_use_p.all;
package body vhdl_package_body_use_p is
  use work.vhdl_package_body_use_p.all;
  function g return integer is
  begin
    return k + 1;
  end function;
  function h return integer is
    use work.vhdl_package_body_use_p.k;
  begin
    return g + k;
  end function;
end package body;

use work.vhdl_package_body_use_p.all;
entity vhdl_package_body_use_own_package is
end entity;

architecture a of vhdl_package_body_use_own_package is
begin
  process
  begin
    assert g = 4 and h = 7 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
