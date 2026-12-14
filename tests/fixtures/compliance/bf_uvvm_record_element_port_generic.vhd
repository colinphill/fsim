-- fsim: top=bf_uvvm_record_element_port_generic(test) std=2008 generic=GC_ADDR_WIDTH=8
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.7.1, 14.3.5: a port's actual may be an element of a
-- record signal whose element constraint uses the enclosing entity's
-- generics; with the top-level generic overridden, the element has the
-- overridden length. UVVM apb_vvc_tb maps `paddr => apb_if.paddr` with
-- `signal apb_if : t_apb_if(paddr(GC_ADDR_WIDTH-1 downto 0), ...)` and runs
-- GC_ADDR_WIDTH 7, 8 and 32; fsim reported FSIM-ELAB-BIND-031 (array length
-- mismatch) for every value but the default.
-- Checked on nvc 1.23.1 (-gGC_ADDR_WIDTH=8): PASS. Vivado xsim 2025.2.1
-- (-generic_top GC_ADDR_WIDTH=8): PASS.
library ieee;
use ieee.std_logic_1164.all;

package bf_uvvm_record_element_port_generic_pkg is
  type t_bus is record
    paddr : std_logic_vector;
    psel  : std_logic;
  end record;
end package;

library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_record_element_port_generic_dut is
  generic (GC_ADDR_WIDTH : integer := 32);
  port (paddr : in std_logic_vector(GC_ADDR_WIDTH - 1 downto 0);
        width : out natural);
end entity;

architecture rtl of bf_uvvm_record_element_port_generic_dut is
begin
  width <= paddr'length;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_record_element_port_generic_pkg.all;

entity bf_uvvm_record_element_port_generic is
  generic (GC_ADDR_WIDTH : integer := 32);
end entity;

architecture test of bf_uvvm_record_element_port_generic is
  signal bus_if : t_bus(paddr(GC_ADDR_WIDTH - 1 downto 0));
  signal width  : natural;
begin
  i_dut : entity work.bf_uvvm_record_element_port_generic_dut
    generic map (GC_ADDR_WIDTH => GC_ADDR_WIDTH)
    port map (paddr => bus_if.paddr, width => width);

  process
  begin
    bus_if.paddr <= (others => '1');
    wait for 1 ns;
    assert width = 8 and bus_if.paddr'length = 8
      report "FAIL width " & integer'image(width) & " "
        & integer'image(bus_if.paddr'length)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
