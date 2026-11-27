-- fsim: top=e5_null_scalar_ranges(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.2.1: "A range constraint is compatible with a subtype if
-- each bound of the range belongs to the subtype or if the range constraint
-- defines a null range." Each range below is null, so it is compatible with
-- its type mark's subtype although its bounds lie outside it; the subtypes
-- keep their bounds ('LEFT, 'RIGHT). Vivado xsim 2025.2.1 accepts it and
-- prints:
--   a 0 -1
--   b 1 0
--   c -1 0
--   s4 300 5
--   v 0 -1
package e5_null_scalar_ranges_pkg is
  subtype a is natural range 0 to -1;
  subtype b is positive range 1 to 0;
end package;

use work.e5_null_scalar_ranges_pkg.all;

entity e5_null_scalar_ranges is
end entity;

architecture test of e5_null_scalar_ranges is
  subtype c is natural range -1 downto 0;
  subtype by is integer range 0 to 255;
  subtype s4 is by range 300 to 5;
begin
  process
    variable v : natural range 0 to -1;
  begin
    report "a " & integer'image(a'left) & " " & integer'image(a'right);
    report "b " & integer'image(b'left) & " " & integer'image(b'right);
    report "c " & integer'image(c'left) & " " & integer'image(c'right);
    report "s4 " & integer'image(s4'left) & " " & integer'image(s4'right);
    report "v " & integer'image(v'subtype'left) & " "
      & integer'image(v'subtype'right);
    assert a'left = 0 and a'right = -1 and b'left = 1 and b'right = 0
      and c'left = -1 and c'right = 0 and s4'left = 300 and s4'right = 5
      and v'subtype'left = 0 and v'subtype'right = -1
      report "wrong null range bounds" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
