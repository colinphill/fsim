-- fsim-expect: FSIM-ELAB-VHARRAYSEL-003 top=m45_generate_target_matrix_index_outside std=2008 only
-- fsim-expect-text: outside its selected source dimension
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 14.5.5, 14.7.2, 8.4: an index of a multidimensional
-- target known at elaboration and outside its dimension (m(2, 0), the
-- first dimension 0 to 1) is an error of the evaluation of the longest
-- static prefix, not a write of the whole signal (F-K-V175, two-dimensional
-- form). Verified on Vivado xsim 2025.2.1: xvhdl rejects it (index 2 out of
-- range 0 to 1).
entity m45_generate_target_matrix_index_outside is
end entity;

architecture a of m45_generate_target_matrix_index_outside is
  type grid is array (0 to 1, 0 to 1) of bit;
  signal m : grid;
begin
  g : for i in 0 to 2 generate
    m(i, 0) <= '1';
  end generate;
end architecture;
