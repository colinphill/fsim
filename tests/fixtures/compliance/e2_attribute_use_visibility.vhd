-- fsim: top=e2_attribute_use_visibility(rtl) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 7.2, 12.4: an attribute declared in a package of the
-- library (IEEE VITAL_Timing declares VITAL_Level0, 1076.4) is visible to an
-- attribute specification through a use clause; no parser special case.
library ieee;
use ieee.vital_timing.all;

entity e2_attribute_use_visibility is
  attribute vital_level0 of e2_attribute_use_visibility : entity is true;
end entity;

-- The architecture reads the attribute through the entity's context clause
-- (13.1: the context clause of a primary unit applies to its secondary units).
architecture rtl of e2_attribute_use_visibility is
begin
  process
  begin
    assert e2_attribute_use_visibility'vital_level0
      report "vital_level0 of the entity is not TRUE" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
