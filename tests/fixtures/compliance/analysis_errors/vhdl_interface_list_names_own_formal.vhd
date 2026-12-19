-- fsim-expect: FSIM-VHDL-NAME-012 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.6.1: a name that denotes an interface object of a
-- parameter interface list shall not appear in any interface declaration of
-- that list except to declare the object (its NOTE: `procedure X (Y1, Y2:
-- INTEGER; Y3: INTEGER range Y1 to Y2)` is illegal). VHDL-2019 permits it.
entity vhdl_interface_list_names_own_formal is
end entity;

architecture a of vhdl_interface_list_names_own_formal is
  procedure x(y1, y2 : integer; y3 : out integer range y1 to y2) is
  begin
    y3 := y2;
  end procedure;
begin
  process
    variable v : integer;
  begin
    x(1, 4, v);
    report integer'image(v);
    wait;
  end process;
end architecture;
-- nvc 1.x (12-19): rejected ("no visible declaration for Y1"); Vivado xsim 2025.2.1 (12-19):
-- rejected (VRFC 10-2908 'y1' cannot be used within its own interface list).
