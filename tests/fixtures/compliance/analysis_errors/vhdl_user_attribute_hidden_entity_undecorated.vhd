-- fsim-expect: FSIM-VHDL-ATTR-002 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 7.2, 8.6, 12.3: within the block, `s` denotes the
-- block-local signal, which hides the architecture's `s`. No attribute
-- specification decorates the block-local signal with `r`, so `s'r` is an
-- error (7.2 NOTE 1); the architecture signal's value does not apply.
entity vhdl_user_attribute_hidden_entity_undecorated is
end entity;

architecture a of vhdl_user_attribute_hidden_entity_undecorated is
  attribute r : integer;
  signal s : bit;
  attribute r of s : signal is 1;
begin
  inner : block
    signal s : bit;
  begin
    check : process
    begin
      assert s'r = 1 severity failure;
      wait;
    end process;
  end block;
end architecture;
