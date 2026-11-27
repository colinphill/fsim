-- fsim-expect: FSIM-VHDL-NAME-007 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.1: the only names allowed as primaries denote objects,
-- values or attributes that yield values; a subtype mark is none of them.
entity k5_type_mark_as_value is
end entity;

architecture a of k5_type_mark_as_value is
  subtype small is integer range 0 to 7;
begin
  process
    variable v : integer;
  begin
    v := small + 1;
    wait;
  end process;
end architecture;
