-- fsim-expect: FSIM-VHDL-NAME-011 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.3, 8.3: a type mark denotes a type or a subtype; the
-- expanded name used as the type mark of subtype S denotes the constant C of
-- package P, an object. Its subtype is written C'SUBTYPE (16.2.2).
package object_as_type_mark_p is
  constant c : integer := 1;
end package;

entity object_as_type_mark is
end entity;

architecture a of object_as_type_mark is
  subtype s is work.object_as_type_mark_p.c;
begin
end architecture;
