-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.2.2.2, 6.5.7.1: the actual associated with a formal
-- parameter of class variable shall be a variable; S is a signal.
-- Expected: FSIM-VHDL-ASSOC-001.
-- fsim-standard: 2008
entity t52 is
end entity;
architecture a of t52 is
  signal s : integer := 0;
  procedure set_one(variable v : out integer) is
  begin
    v := 1;
  end procedure;
begin
  process
  begin
    set_one(s);
    wait;
  end process;
end architecture;
