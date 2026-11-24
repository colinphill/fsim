-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.12: ARRAY_SUBTYPE_MIRROR_PT.LENGTH returns INDEX, an
-- integer type of its own (5.2.3.1). The call asm.length(1) (9.3.4, 5.6.2)
-- therefore has no interpretation of type NATURAL, a subtype of INTEGER, as
-- the variable assignment to K requires (10.6.2.1, 12.5).
use std.reflection.all;

entity k3_reflection_length_natural_assignment is
end entity;

architecture a of k3_reflection_length_natural_assignment is
  type arr_t is array (1 to 3) of integer;
begin
  process
    variable st  : subtype_mirror;
    variable asm : array_subtype_mirror;
    variable k   : natural;
  begin
    st := arr_t'reflect;
    asm := st.to_array;
    k := asm.length(1);
    wait;
  end process;
end architecture;
