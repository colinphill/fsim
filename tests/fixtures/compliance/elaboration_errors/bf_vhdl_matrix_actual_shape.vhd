-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=bf_vhdl_matrix_actual_shape std=2008
-- fsim-expect-text: does not have the formal's length
-- SPDX-License-Identifier: Apache-2.0
-- An actual has the length of the formal in each dimension, not only as many
-- elements (IEEE 1076-2008 4.2.2.1, 9.3.6).
entity bf_vhdl_matrix_actual_shape is
end entity;

architecture test of bf_vhdl_matrix_actual_shape is
  type grid is array (natural range <>, natural range <>) of integer;
  subtype two_by_three is grid(0 to 1, 0 to 2);
  subtype three_by_two is grid(0 to 2, 0 to 1);
  procedure read (value : two_by_three) is
  begin
    report integer'image(value(1, 2));
  end procedure;
begin
  process
    variable source : three_by_two := ((1, 2), (3, 4), (5, 6));
    variable target : two_by_three;
    variable run : boolean := true;
  begin
    if run then
      read(source);
    end if;
    report integer'image(target(1, 2));
    wait;
  end process;
end architecture;
