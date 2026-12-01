-- fsim-expect-run: top=be_vhdl_allocator_index_subtype std=2008
-- fsim-expect-text: outside its index subtype
-- SPDX-License-Identifier: Apache-2.0
-- An allocator's index constraint shall be compatible with the index subtype
-- of the designated array type (IEEE 1076-2008 5.3.2.2, 9.3.7): -2 is not a
-- NATURAL, BIT_VECTOR's index subtype (16.3). Checked when the allocator is
-- evaluated, in the process.
entity be_vhdl_allocator_index_subtype is
end entity;
architecture a of be_vhdl_allocator_index_subtype is
begin
  process
    type bp is access bit_vector;
    variable q : bp;
  begin
    q := new bit_vector(-2 to 0);
    report "allocated " & integer'image(q'length);
    wait;
  end process;
end architecture;
