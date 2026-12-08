-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.2.4.1, 12.3: the signal NS declared in the architecture
-- hides STD.STANDARD's unit NS of TIME within it, so the unit name of
-- `1 ns` denotes the signal, no unit. nvc 1.23.1 and Vivado xsim 2025.2.1
-- refuse it.
entity vhdl_physical_unit_hidden_by_signal is
end entity;

architecture a of vhdl_physical_unit_hidden_by_signal is
  signal ns : bit;
begin
  process
  begin
    wait for 1 ns;
    wait;
  end process;
end architecture;
