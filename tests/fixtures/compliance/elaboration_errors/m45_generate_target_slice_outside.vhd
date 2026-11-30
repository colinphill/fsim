-- fsim-expect: FSIM-ELAB-VHARRAYSEL-003 top=m45_generate_target_slice_outside std=2008 only
-- fsim-expect-text: outside its selected source dimension
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 14.5.5, 14.7.2, 8.5: elaboration evaluates the longest
-- static prefix of each signal assignment target; in the last generate
-- iteration the non-null slice s(5 downto 4) has its bounds outside 3 downto 0
-- (the other iterations' slices are disjoint).
-- It used to fall back to a write of the whole signal and report multiple
-- sources (F-K-V175, slice form). Verified on Vivado xsim 2025.2.1: xvhdl
-- rejects it (left bound 5 of slice out of range).
entity m45_generate_target_slice_outside is
end entity;

architecture a of m45_generate_target_slice_outside is
  signal s : bit_vector(3 downto 0);
begin
  g : for i in 0 to 2 generate
    s(2 * i + 1 downto 2 * i) <= "11";
  end generate;
end architecture;
