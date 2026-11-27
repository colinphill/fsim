-- fsim: top=vhdl_elab_signal_attributes_declarative(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.1, 16.2.2, 16.2.3: an attribute of a signal's subtype
-- ('LENGTH, 'RANGE, 'SUBTYPE, 'HIGH) reads no value of the signal, so it may
-- appear in the declarative items of the architecture and of a process.
-- Expected values from the LRM; not verified on a commercial simulator.
entity vhdl_elab_signal_attributes_declarative is
end entity;

architecture sim of vhdl_elab_signal_attributes_declarative is
  signal s : bit_vector(3 downto 0) := "1010";
  constant width : integer := s'length;
  subtype same is bit_vector(s'range);
begin
  process
    variable v : bit_vector(s'length - 1 downto 0);
    variable w : integer := s'length;
    variable x : s'subtype;
    variable y : same;
    variable top : integer := s'high;
  begin
    assert v'length = 4 and w = 4 and x'length = 4 and y'left = 3
      severity failure;
    assert width = 4 and top = 3 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
