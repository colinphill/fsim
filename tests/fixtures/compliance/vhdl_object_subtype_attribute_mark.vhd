-- fsim: top=vhdl_object_subtype_attribute_mark(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.2: O'SUBTYPE of an object O is the fully constrained
-- subtype of O, and may be used as a type mark (6.3); an alias of a type is
-- a type mark too (6.6.3). Objects themselves are no type marks (6.3).
package vhdl_object_subtype_attribute_mark_p is
  constant c : integer range 0 to 9 := 1;
  alias int_t is integer;
end package;

use work.vhdl_object_subtype_attribute_mark_p.all;
entity vhdl_object_subtype_attribute_mark is
end entity;

architecture a of vhdl_object_subtype_attribute_mark is
  signal s : bit_vector(3 downto 0) := "1010";
  subtype cs is work.vhdl_object_subtype_attribute_mark_p.c'subtype;
  subtype ss is s'subtype;
begin
  process
    variable v : ss;
    variable w : cs := 9;
    variable i : int_t := -5;
  begin
    v := s;
    assert v'length = 4 and v'left = 3 and v = "1010" severity failure;
    assert cs'high = 9 and cs'low = 0 and w = 9 severity failure;
    assert i = -5 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
