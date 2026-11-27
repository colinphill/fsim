-- fsim-expect: FSIM-VHDL-NAME-011 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.3: a type mark denotes a type or a subtype; the type mark
-- of the variable V denotes the signal S, an object (6.4.2.3). Its subtype
-- is written S'SUBTYPE (16.2.2).
entity signal_as_type_mark is
end entity;

architecture a of signal_as_type_mark is
  signal s : bit_vector(3 downto 0);
begin
  process
    variable v : s;
  begin
    wait;
  end process;
end architecture;
