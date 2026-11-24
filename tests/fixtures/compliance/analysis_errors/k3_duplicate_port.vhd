-- fsim-expect: FSIM-VHDL-SEM-002 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.3: two ports of one entity are homographs; a reference to
-- the name cannot select either (moved from the direct-HIR lowering test's
-- ambiguous variant, which resolved names by spelling at elaboration).
entity k3_duplicate_port is
  port (a : in bit; q : out bit; q : out bit);
end entity;

architecture rtl of k3_duplicate_port is
begin
  drive : process (a)
  begin
    q <= a;
  end process;
end architecture;
