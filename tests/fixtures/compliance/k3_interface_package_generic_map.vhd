-- fsim: top=k3_interface_package_generic_map(rtl) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.5, 6.5.7.2: an interface package declared with a
-- generic map that associates actuals (`generic map (bias => 3)`) accepts
-- only an instance of its uninstantiated package whose generics have those
-- actuals. Two instances of one template with different generics: p3
-- (bias 3) conforms and is passed; its members are the leaf's api members,
-- so api.apply(2) = 2 + 3 = 5. p5 (bias 5) is another instance of the same
-- template that is not passed here (the elaboration-error fixture
-- k3_interface_package_generic_map_mismatch passes it and is rejected).
package k3_ipgm_math is
  generic (bias : integer := 1);
  constant offset : integer := bias;
  function apply(value : integer) return integer;
end package;

package body k3_ipgm_math is
  function apply(value : integer) return integer is
  begin
    return value + offset;
  end function;
end package body;

entity k3_ipgm_leaf is
  generic (package api is new work.k3_ipgm_math generic map (bias => 3));
  port (o : out integer);
end entity;

architecture rtl of k3_ipgm_leaf is
begin
  process
  begin
    o <= api.apply(2) + api.bias * 0;
    wait;
  end process;
end architecture;

entity k3_interface_package_generic_map is
end entity;

architecture rtl of k3_interface_package_generic_map is
  package p3 is new work.k3_ipgm_math generic map (bias => 3);
  package p5 is new work.k3_ipgm_math generic map (bias => 5);
  signal r3 : integer := 0;
begin
  u3: entity work.k3_ipgm_leaf generic map (api => p3) port map (o => r3);

  process
  begin
    wait for 1 ns;
    if r3 = 5 and p5.apply(2) = 7 then
      report "PASS";
    else
      report "r3=" & integer'image(r3) & " p5.apply(2)="
        & integer'image(p5.apply(2)) severity failure;
    end if;
    wait;
  end process;
end architecture;
