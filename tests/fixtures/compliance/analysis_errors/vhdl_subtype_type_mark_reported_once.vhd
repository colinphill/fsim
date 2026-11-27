-- fsim-expect: FSIM-VHDL-NAME-011 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.3: the type mark of the subtype declaration S denotes the
-- constant C, an object. The one written type mark is reported once, though
-- the subtype declaration's indication is also its type definition's base.
entity vhdl_subtype_type_mark_reported_once is
end entity;

architecture a of vhdl_subtype_type_mark_reported_once is
  constant c : integer := 1;
  subtype s is c;
begin
end architecture;
