-- fsim-expect: FSIM-VHDL-PARSE-029 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.3.5, 9.3.7: the allocator `new qualified_expression`
-- writes a type mark before the apostrophe (type_mark ' ( expression )),
-- never a subtype indication with an index constraint; `new
-- bit_vector(1 to 3)` is the allocator `new subtype_indication`, which the
-- apostrophe cannot follow.
entity vhdl_qualified_allocator_constraint is
end entity;

architecture a of vhdl_qualified_allocator_constraint is
begin
  process
    type ptr is access bit_vector;
    variable p : ptr;
  begin
    p := new bit_vector(1 to 3)'("101");
    wait;
  end process;
end architecture;
