-- fsim: top=vhdl_configuration_generate_index_visibility_cfg std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 3.4.2, 12.3, 12.4: the generate specification of a block
-- configuration (`for g(k - offset)`) is a static expression of the type of
-- the generate parameter. Its names are resolved by visibility: K is made
-- visible by the configuration's use clause (another package declares a
-- homograph K, used by the architecture by selection but not visible
-- there), and OFFSET is declared in the configured architecture, visible at
-- the end of its declarative part.
-- K - OFFSET = 2 - 1 selects the occurrence g(1) only; g(0) and g(K) are
-- configured with the plain cell.
package vcgiv_pk is
  constant k : integer := 2;
end package;

package vcgiv_other is
  constant k : integer := 0;
end package;

entity vcgiv_cell is
  port (i : in bit; o : out bit);
end entity;

architecture inverted of vcgiv_cell is
begin
  o <= not i;
end architecture;

architecture plain of vcgiv_cell is
begin
  o <= i;
end architecture;

entity vhdl_configuration_generate_index_visibility is
end entity;

architecture sim of vhdl_configuration_generate_index_visibility is
  constant offset : integer := 1;
  -- The homograph K of the other package, named by selection (8.3).
  constant zero : integer := work.vcgiv_other.k;
  component vcgiv_cell is
    port (i : in bit; o : out bit);
  end component;
  signal x : bit_vector(0 to 2) := (others => bit'val(zero));
  signal y : bit_vector(0 to 2);
begin
  g : for n in 0 to 2 generate
    u : vcgiv_cell port map (i => x(n), o => y(n));
  end generate;

  process
  begin
    wait for 1 ns;
    if y = "010" then
      report "PASS";
    else
      report "FAIL: only g(1) is configured with the inverted cell" severity error;
    end if;
    wait;
  end process;
end architecture;

use work.vcgiv_pk.all;
configuration vhdl_configuration_generate_index_visibility_cfg of vhdl_configuration_generate_index_visibility is
  for sim
    for g(0)
      for u : vcgiv_cell
        use entity work.vcgiv_cell(plain);
      end for;
    end for;
    for g(k - offset)
      for u : vcgiv_cell
        use entity work.vcgiv_cell(inverted);
      end for;
    end for;
    for g(k)
      for u : vcgiv_cell
        use entity work.vcgiv_cell(plain);
      end for;
    end for;
  end for;
end configuration;
