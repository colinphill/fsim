-- fsim: top=k3_use_instance_type_component std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.9, 12.4, 7.3.3: the subtypes a package instance declares
-- are made visible to an entity and to an architecture by use clauses
-- (`L.P.all` and `L.P.X`); a component declaration names them in its ports,
-- and the default binding pairs the component with the entity whose ports
-- have the same types.
package k3_uitc_generic_pkg is
  generic (WIDTH : positive);
  subtype word_t is bit_vector(WIDTH - 1 downto 0);
  subtype count_t is integer range 0 to WIDTH;
end package;

package k3_uitc_pkg is new work.k3_uitc_generic_pkg generic map (WIDTH => 4);

use work.k3_uitc_pkg.all;
entity k3_uitc_leaf is
  port (word_in : in word_t; count_out : out count_t);
end entity;

architecture rtl of k3_uitc_leaf is
begin
  process (word_in)
    variable ones : count_t;
  begin
    ones := 0;
    for i in word_in'range loop
      if word_in(i) = '1' then
        ones := ones + 1;
      end if;
    end loop;
    count_out <= ones;
  end process;
end architecture;

use work.k3_uitc_pkg.word_t;
use work.k3_uitc_pkg.count_t;
entity k3_use_instance_type_component is
end entity;

architecture sim of k3_use_instance_type_component is
  component k3_uitc_leaf is
    port (word_in : in word_t; count_out : out count_t);
  end component;
  signal word : word_t := "1011";
  signal count : count_t;
begin
  u : component k3_uitc_leaf
    port map (word_in => word, count_out => count);

  check : process
  begin
    wait for 1 ns;
    assert word'length = 4
      report "FAIL: package instance word_t has the wrong length"
      severity failure;
    assert count = 3
      report "FAIL: the component bound to the wrong entity: "
        & integer'image(count)
      severity failure;
    word <= "1111";
    wait for 1 ns;
    assert count = count_t'high
      report "FAIL: count_t'high is not the instance's WIDTH"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
