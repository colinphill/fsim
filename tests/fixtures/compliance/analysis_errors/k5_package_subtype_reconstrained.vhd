-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.3.2.2: an index constraint applies only to an
-- unconstrained array type; VEC_T is already constrained.
package k5_package_vector_types is
  subtype vec_t is bit_vector(3 downto 0);
  subtype re_t is vec_t(1 downto 0);
end package;
