-- fsim-expect: FSIM-ELAB-BIND-056 top=e3_iap_top stage=compile
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.5, 6.5.7.2, 4.9: as e3_interface_array_named, with the
-- interface package actual associated by position: the port's type in the
-- instance (a's arr_t) differs from the actual signal's (b's arr_t), checked
-- when the instantiating architecture is analyzed (6.5.7.1).
package e3_iap_template is
  generic (n : integer);
  type arr_t is array (0 to n - 1) of bit;
end package;

entity e3_iap_leaf is
  generic (package p is new work.e3_iap_template generic map (<>));
  port (v : in p.arr_t);
end entity;
architecture rtl of e3_iap_leaf is
begin
end architecture;

entity e3_iap_top is
end entity;
architecture rtl of e3_iap_top is
  package a is new work.e3_iap_template generic map (n => 4);
  package b is new work.e3_iap_template generic map (n => 4);
  signal s : b.arr_t;
begin
  u : entity work.e3_iap_leaf generic map (a) port map (v => s);
end architecture;
