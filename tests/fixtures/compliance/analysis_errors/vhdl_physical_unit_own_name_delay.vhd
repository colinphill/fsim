-- fsim-expect: FSIM-VHDL-NAME-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.2.4.1, 12.3, 12.4 a): the unit name of a physical literal
-- is a name resolved by visibility. In entity NS the name NS denotes the
-- entity, which hides STD.STANDARD's unit NS of TIME, so `1 ns` has no unit.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 refuse it.
entity ns is
end entity;

architecture a of ns is
begin
  process
  begin
    wait for 1 ns;
    wait;
  end process;
end architecture;
