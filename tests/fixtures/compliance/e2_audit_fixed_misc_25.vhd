-- fsim: top=e2_audit_fixed_misc_25(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.4 fixed_generic_pkg (ieee.fixed_pkg): TO_X01, TO_X01Z and
-- TO_UX01 of a null UFIXED/SFIXED return a null array
-- (third_party/ieee-1076-2019/ieee/fixed_generic_pkg-body.vhdl :3277-3310,
-- through the std_logic_1164 vector mappings), assigned to a null target
-- (F-E2-185). Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_25 is
end entity e2_audit_fixed_misc_25;

architecture t of e2_audit_fixed_misc_25 is
begin
  process
    variable ok : boolean := true;
    variable n : ufixed(-1 downto 0);
    variable sn : sfixed(-1 downto 0);
  begin
    n := to_x01(n);
    ok := ok and n'length = 0;
    sn := to_ux01(sn);
    ok := ok and sn'length = 0;
    sn := to_x01z(sn);
    ok := ok and sn'length = 0;
    sn := to_x01(sn);
    ok := ok and sn'length = 0;
    assert ok report "fixed_misc_25: FAIL" severity error;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
