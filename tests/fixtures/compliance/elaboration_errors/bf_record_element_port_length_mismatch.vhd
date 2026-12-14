-- fsim-expect: FSIM-ELAB-BIND-031 top=bf_record_element_port_length_mismatch std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.7.1, 14.3.5: an actual's length must match its
-- formal's. The actual is an element of a record signal whose constraint
-- uses the parent's generic (8 bits); the formal is one bit wider
-- (nvc 1.23.1: "actual length 8 does not match formal length 9").
library ieee;
use ieee.std_logic_1164.all;

package bf_record_element_port_length_mismatch_pkg is
  type t_bus is record
    addr : std_logic_vector;
  end record;
end package;

library ieee;
use ieee.std_logic_1164.all;

entity bf_record_element_port_length_mismatch_dut is
  generic (W : integer := 32);
  port (addr : in std_logic_vector(W - 1 downto 0));
end entity;

architecture rtl of bf_record_element_port_length_mismatch_dut is
begin
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_record_element_port_length_mismatch_pkg.all;

entity bf_record_element_port_length_mismatch is
  generic (GC_W : integer := 8);
end entity;

architecture test of bf_record_element_port_length_mismatch is
  signal bus_if : t_bus(addr(GC_W - 1 downto 0));
begin
  i_dut : entity work.bf_record_element_port_length_mismatch_dut
    generic map (W => GC_W + 1)
    port map (addr => bus_if.addr);
end architecture;
