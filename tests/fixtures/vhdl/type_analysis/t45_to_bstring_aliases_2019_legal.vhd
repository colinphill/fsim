-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.3.2.4 (p. 65) and 16.3 (p. 300): TO_BSTRING, TO_BINARY_STRING, TO_OCTAL_STRING and TO_HEX_STRING are aliases of BIT_VECTOR's TO_STRING, TO_OSTRING, TO_HSTRING.
-- Expected: success.
-- fsim-standard: 2019
entity t45 is
end entity;
architecture a of t45 is
  constant v : bit_vector(1 to 6) := "101110";
  constant a : string := to_bstring(v);
  constant b : string := to_binary_string(v);
  constant c : string := to_octal_string(v);
  constant d : string := to_hex_string(v & "00");
begin
end architecture;
