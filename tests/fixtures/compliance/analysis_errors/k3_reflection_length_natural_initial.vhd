-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.12: ARRAY_SUBTYPE_MIRROR_PT.LENGTH returns INDEX, an
-- integer type of its own (5.2.3.1). The call asm.length(1) (9.3.4, 5.6.2)
-- therefore has no interpretation of type NATURAL, a subtype of INTEGER, as
-- the initial value of K requires (6.4.2.4, 12.5).
use std.reflection.all;

entity k3_reflection_length_natural_initial is
end entity;

architecture a of k3_reflection_length_natural_initial is
begin
  process
    variable asm : array_subtype_mirror;
    variable k   : natural := asm.length(1);
  begin
    wait;
  end process;
end architecture;
