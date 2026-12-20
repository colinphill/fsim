-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 2 legal type-analysis cases of VHDL-1993; the file must compile (run_type_case.cmake).

-- ==== t27_image_attribute_legal ====
-- IEEE 1076-1993 14.1: T'IMAGE(X) yields STRING.
-- Expected: success.
-- fsim-standard: 1993
entity t27 is
end entity;
architecture a of t27 is
begin
  process
    variable s : string(1 to 1);
  begin
    s := integer'image(7);
    wait;
  end process;
end architecture;

-- ==== t29_sll_1993_legal ====
-- IEEE 1076-1993 7.2.3: sll is a predefined shift operator on BIT_VECTOR.
-- Expected: success.
-- fsim-standard: 1993
entity t29 is
end entity;
architecture a of t29 is
begin
  process
    variable v : bit_vector(1 to 4);
  begin
    v := v sll 1;
    wait;
  end process;
end architecture;
