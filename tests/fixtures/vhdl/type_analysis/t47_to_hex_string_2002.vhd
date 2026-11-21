-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2002 STANDARD equals 1076-1993 (no TO_HEX_STRING; aliases added by IEEE 1076-2008 5.3.2.4 p. 51 and 16.3 p. 265).
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2002
entity t47 is
end entity;
architecture a of t47 is
  constant v : bit_vector(1 to 4) := "1010";
  constant a : string := to_hex_string(v);
begin
end architecture;
