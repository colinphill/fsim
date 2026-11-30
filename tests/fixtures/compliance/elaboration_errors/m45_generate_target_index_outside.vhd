-- fsim-expect: FSIM-ELAB-VHARRAYSEL-003 top=m45_generate_target_index_outside std=2008 only
-- fsim-expect-text: outside its selected source dimension
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 14.5.5, 14.7.2, 8.4: elaboration evaluates the longest
-- static prefix of each signal assignment target to create the drivers;
-- in the last generate iteration s(4) selects outside 3 downto 0. It used
-- to fall back to a write of the whole signal and report multiple sources
-- (F-K-V175). Verified on Vivado xsim 2025.2.1: xvhdl rejects it.
entity m45_generate_target_index_outside is
end entity;

architecture a of m45_generate_target_index_outside is
  signal s : bit_vector(3 downto 0);
begin
  g : for i in 0 to 4 generate
    s(i) <= '1';
  end generate;
end architecture;
