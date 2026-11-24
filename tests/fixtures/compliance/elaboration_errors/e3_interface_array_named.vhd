-- fsim-expect: FSIM-VHDL-TYPE-001 top=e3_iab_top stage=compile
-- fsim-expect-text: no interpretation of 's'
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.5, 6.5.7.2, 4.9, 12.5: the port of type `p.arr_t` of an
-- interface package denotes, in the instance, the array type of the package
-- instance the generic map associates with p (here a). Each instance declares
-- its own nominal type, so a signal of b's arr_t is of another type; the named
-- association decides the actual at analysis.
package e3_iab_template is
  generic (n : integer);
  type arr_t is array (0 to n - 1) of bit;
end package;

entity e3_iab_leaf is
  generic (package p is new work.e3_iab_template generic map (<>));
  port (v : in p.arr_t);
end entity;
architecture rtl of e3_iab_leaf is
begin
end architecture;

entity e3_iab_top is
end entity;
architecture rtl of e3_iab_top is
  package a is new work.e3_iab_template generic map (n => 4);
  package b is new work.e3_iab_template generic map (n => 4);
  signal s : b.arr_t;
begin
  u : entity work.e3_iab_leaf generic map (p => a) port map (v => s);
end architecture;
