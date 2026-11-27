-- SPDX-License-Identifier: Apache-2.0
-- The subtypes type marks denote in the VHPI model (IEEE 1076-2019 6.3,
-- 16.3, 19.4.3): a signal of the predefined subtype DELAY_LENGTH has that
-- subtype (TIME range 0 fs to TIME'HIGH) as its type, not TIME; a signal of
-- NATURAL has NATURAL; an array subtype with a declared index subtype keeps
-- its index constraint; a REAL subtype whose bounds are package constants
-- (one of them deferred, 4.8) has those bounds. Expected values from the
-- LRM, not verified on a commercial simulator (VHPI).
package p is
  constant lo : real := 1.5;
  constant hi : real;
end package;

package body p is
  constant hi : real := 2.5;
end package body;

use work.p.all;
entity top is
end entity;

architecture a of top is
  subtype idx is integer range 5 to 10;
  type str is array (idx range <>) of character;
  signal s : str(6 to 8);
  subtype rs is real range lo to hi;
  signal r : rs;
  signal d : delay_length;
  signal n : natural;
begin
end architecture;
