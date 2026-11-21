-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.4 (p. 51) and 16.3 (p. 265): TO_BSTRING, TO_BINARY_STRING, TO_OCTAL_STRING and TO_HEX_STRING are aliases of BIT_VECTOR's TO_STRING, TO_OSTRING, TO_HSTRING.
-- Expected: success.
-- fsim-standard: 2008
entity t44 is
end entity;
architecture a of t44 is
  constant v : bit_vector(1 to 6) := "101110";
  constant a : string := to_bstring(v);
  constant b : string := to_binary_string(v);
  constant c : string := to_octal_string(v);
  constant d : string := to_hex_string(v & "00");
  constant e : boolean := to_bstring(v) = to_string(v);
begin
end architecture;
