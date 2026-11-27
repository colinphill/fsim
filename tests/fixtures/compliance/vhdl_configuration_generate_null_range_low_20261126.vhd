-- fsim: top=vhdl_configuration_generate_null_range_low_20261126_cfg std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 3.4.2, 16.2.2: the generate specification of a block
-- configuration is a static expression. T'LOW and T'HIGH follow the
-- direction of T's range, not the order of its bounds: for the null range
-- NR = 2 to 1, NR'LOW is 2 (T'LEFT of an ascending range), so `for g(nr'low)`
-- selects g(2); `for g(dn'high - base - base)` selects g(1). g(0) and g(3)
-- keep the default binding (the most recently analyzed architecture, a1).
-- Verified on Vivado xsim 2025.2.1 (g(1) and g(2) bound to a2).
package vcgnrl_pkg is
  subtype nr is integer range 2 to 1;
  subtype dn is integer range 3 downto 0;
  constant base : integer := 1;
end package;

entity vcgnrl_leaf is
  generic (v : integer := 0);
  port (o : out integer);
end entity;

architecture a2 of vcgnrl_leaf is
begin
  o <= 200 + v;
end architecture;

architecture a1 of vcgnrl_leaf is
begin
  o <= 100 + v;
end architecture;

entity vhdl_configuration_generate_null_range_low_20261126 is
end entity;

architecture rtl of vhdl_configuration_generate_null_range_low_20261126 is
  component vcgnrl_leaf is
    generic (v : integer := 0);
    port (o : out integer);
  end component;
  type results is array (0 to 3) of integer;
  signal r : results;
begin
  g : for i in 0 to 3 generate
    u : vcgnrl_leaf generic map (v => i) port map (o => r(i));
  end generate;

  check : process
  begin
    wait for 1 ns;
    assert r = (100, 201, 202, 103)
      report "FAIL: r = " & integer'image(r(0)) & " " & integer'image(r(1))
        & " " & integer'image(r(2)) & " " & integer'image(r(3))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

use work.vcgnrl_pkg.all;
configuration vhdl_configuration_generate_null_range_low_20261126_cfg of vhdl_configuration_generate_null_range_low_20261126 is
  for rtl
    for g(nr'low)
      for u : vcgnrl_leaf
        use entity work.vcgnrl_leaf(a2);
      end for;
    end for;
    for g(dn'high - base - base)
      for u : vcgnrl_leaf
        use entity work.vcgnrl_leaf(a2);
      end for;
    end for;
  end for;
end configuration;
