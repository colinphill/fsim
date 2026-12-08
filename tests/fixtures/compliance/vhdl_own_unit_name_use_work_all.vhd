-- fsim: top=vhdl_own_unit_name_use_work_all std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.3, 12.4: `use work.all;` makes the package's own name
-- potentially visible in its body; that is the same named entity as the
-- design unit, not a homograph of it, so the expanded name
-- VHDL_OWN_UNIT_NAME_PKG.K in the body denotes the package's constant
-- (12.1: the declaration and the body are one declarative region). Vivado
-- xsim 2025.2.1 prints PASS; nvc 1.23.1 takes the name for the body and
-- refuses K, with or without the use clause.
package vhdl_own_unit_name_pkg is
  constant k : integer := 3;
  function twice return integer;
end package;

use work.all;
package body vhdl_own_unit_name_pkg is
  function twice return integer is
  begin
    return 2 * vhdl_own_unit_name_pkg.k;
  end function;
end package body;

use work.vhdl_own_unit_name_pkg.all;
entity vhdl_own_unit_name_use_work_all is
end entity;

architecture sim of vhdl_own_unit_name_use_work_all is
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
