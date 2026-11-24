-- fsim: top=e3_interface_array_types(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.5, 6.5.7.2, 4.9: a port of type `p.arr_t` of an interface
-- package has, in each instance, the array type of the package instance the
-- generic map associates with p; signals of the associated instance's type are
-- legal actuals, for either instance, by name or by position. The types'
-- implicit operations are declared in the instance regions (5.3.2.4, 9.2):
-- use clauses make them visible (12.4).
package e3_iat_template is
  generic (n : integer);
  type arr_t is array (0 to n - 1) of bit;
end package;

entity e3_iat_leaf is
  generic (package p is new work.e3_iat_template generic map (<>));
  port (v : in p.arr_t; w : out p.arr_t);
end entity;
architecture rtl of e3_iat_leaf is
  use p.all;
begin
  w <= not v;
end architecture;

entity e3_interface_array_types is
end entity;
architecture test of e3_interface_array_types is
  package a is new work.e3_iat_template generic map (n => 4);
  package b is new work.e3_iat_template generic map (n => 2);
  signal s, s_out : a.arr_t;
  signal t, t_out : b.arr_t;
  use a.all;
  use b.all;
begin
  u : entity work.e3_iat_leaf generic map (p => a) port map (v => s, w => s_out);
  x : entity work.e3_iat_leaf generic map (b) port map (v => t, w => t_out);
  process
  begin
    s <= "1010";
    t <= "01";
    wait for 1 ns;
    assert s_out = "0101" severity failure;
    assert t_out = "10" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
