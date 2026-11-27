-- fsim-expect: FSIM-VHDL-NAME-010 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 8.3: an expanded name whose prefix denotes a process is
-- allowed only within that process.
entity k5_construct_expanded_name_outside is
end entity;

architecture a of k5_construct_expanded_name_outside is
  signal s : integer;
begin
  inner : process
    variable count : integer := 0;
  begin
    wait;
  end process;

  outer : process
  begin
    s <= inner.count;
    wait;
  end process;
end architecture;
