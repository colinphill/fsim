-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 14.2 has no TO_BSTRING (aliases added by IEEE 1076-2008 5.3.2.4 p. 51 and 16.3 p. 265).
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 1993
entity t46 is
end entity;
architecture a of t46 is
  constant v : bit_vector(1 to 3) := "101";
  constant a : string := to_bstring(v);
begin
end architecture;
