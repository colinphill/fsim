-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.2.1, 5.3.2.2 (via 6.3): the bounds of the range
-- constraint of a subtype indication are of the type its type mark denotes;
-- 1.5 is no INTEGER value.
entity vhdl_subtype_bound_wrong_type is
end entity;

architecture a of vhdl_subtype_bound_wrong_type is
  subtype z is integer range 10 downto 1.5;
begin
end architecture;
