-- fsim: top=bf_uvvm_record_numeric_std_resolved(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.4.2.3, 14.7.3.2, 16.8.5.2: a record signal whose elements
-- are all of resolved subtypes may have several sources; NUMERIC_STD's
-- UNSIGNED is `(resolved) UNRESOLVED_UNSIGNED`, resolved element by element
-- by STD_LOGIC_1164.RESOLVED. UVVM's t_sbi_if (cs : std_logic; addr :
-- unsigned; ...) is driven by a VVC and a DUT; fsim reported
-- FSIM-ELAB-DRV-001 (unresolved signal with multiple sources).
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package bf_uvvm_record_numeric_std_resolved_pkg is
  type t_if is record
    cs    : std_logic;
    addr  : unsigned;
    wdata : std_logic_vector;
  end record;
end package;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_uvvm_record_numeric_std_resolved_pkg.all;

entity bf_uvvm_record_numeric_std_resolved_driver is
  port (bus_if : inout t_if);
end entity;

architecture rtl of bf_uvvm_record_numeric_std_resolved_driver is
begin
  process
  begin
    bus_if.cs    <= 'Z';
    bus_if.addr  <= "ZZ01";
    bus_if.wdata <= "ZZZZZZZZ";
    wait for 1 ns;
    bus_if.cs <= '1';
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_uvvm_record_numeric_std_resolved_pkg.all;

entity bf_uvvm_record_numeric_std_resolved is
end entity;

architecture test of bf_uvvm_record_numeric_std_resolved is
  signal bus_if : t_if(addr(3 downto 0), wdata(7 downto 0));
begin
  i_driver : entity work.bf_uvvm_record_numeric_std_resolved_driver
    port map (bus_if => bus_if);

  process
  begin
    bus_if.cs    <= 'Z';
    bus_if.addr  <= "10ZZ";
    bus_if.wdata <= x"A5";
    wait for 2 ns;
    assert bus_if.cs = '1' report "FAIL cs" severity failure;
    assert std_logic_vector(bus_if.addr) = "1001"
      report "FAIL addr " & to_string(std_logic_vector(bus_if.addr))
      severity failure;
    assert bus_if.wdata = x"A5" report "FAIL wdata" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
