-- fsim-expect-run: top=bf_vhdl_matrix_assignment_shape std=2008
-- fsim-expect-text: length does not match
-- SPDX-License-Identifier: Apache-2.0
-- The value of an assignment has the length of the target in each dimension,
-- not only as many elements (IEEE 1076-2008 10.6.2.1).
entity bf_vhdl_matrix_assignment_shape is
end entity;

architecture test of bf_vhdl_matrix_assignment_shape is
  type grid is array (natural range <>, natural range <>) of integer;
  subtype two_by_three is grid(0 to 1, 0 to 2);
  subtype three_by_two is grid(0 to 2, 0 to 1);
begin
  process
    variable source : three_by_two := ((1, 2), (3, 4), (5, 6));
    variable target : two_by_three;
    variable run : boolean := true;
  begin
    if run then
      target := source;
    end if;
    report integer'image(target(1, 2));
    wait;
  end process;
end architecture;
