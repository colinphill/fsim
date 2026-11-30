-- fsim-expect: FSIM-VHDL-TYPE-007 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 and 2019 8.1: prefix ::= name | function_call. A type
-- conversion (9.3.6) is neither, so `bit_vector(u)'length` is no attribute
-- name (F-K-V181, owner 11-28). Vivado xsim 2025.2.1 accepts it, which is
-- an extension. fsim rejected it only at elaboration (FSIM-ELAB-HIR-001).
entity m45_conversion_attribute_prefix is
end entity;

architecture test of m45_conversion_attribute_prefix is
  type bits is array (natural range <>) of bit;
  function conv_length(x : integer) return natural is
    variable u : bits(1 to x + 2);
  begin
    return bit_vector(u)'length;
  end function;
begin
  p : process
  begin
    report integer'image(conv_length(4));
    wait;
  end process;
end architecture;
