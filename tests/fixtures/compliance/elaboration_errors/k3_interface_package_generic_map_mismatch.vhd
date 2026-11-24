-- fsim-expect: FSIM-ELAB-VHPKG-008 top=k3_interface_package_generic_map_mismatch std=2008
-- fsim-expect-text: package instance actual 'p5' does not conform to the interface package generic map for 'api'
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.5, 6.5.7.2: an interface package declared with a
-- generic map that associates actuals (`generic map (bias => 3)`) accepts
-- only an instance whose generics have those actuals. p3 and p5 are
-- instances of the one template; p5 (bias 5) does not conform and is an
-- error, while p3 (bias 3) passed to another instance of the same entity
-- is accepted (the compliance fixture k3_interface_package_generic_map).
package k3_ipgmm_math is
  generic (bias : integer := 1);
  constant offset : integer := bias;
end package;

entity k3_ipgmm_leaf is
  generic (package api is new work.k3_ipgmm_math generic map (bias => 3));
  port (o : out integer);
end entity;

architecture rtl of k3_ipgmm_leaf is
begin
  o <= api.offset;
end architecture;

entity k3_interface_package_generic_map_mismatch is
end entity;

architecture rtl of k3_interface_package_generic_map_mismatch is
  package p3 is new work.k3_ipgmm_math generic map (bias => 3);
  package p5 is new work.k3_ipgmm_math generic map (bias => 5);
  signal r3, r5 : integer := 0;
begin
  u3: entity work.k3_ipgmm_leaf generic map (api => p3) port map (o => r3);
  u5: entity work.k3_ipgmm_leaf generic map (api => p5) port map (o => r5);
end architecture;
