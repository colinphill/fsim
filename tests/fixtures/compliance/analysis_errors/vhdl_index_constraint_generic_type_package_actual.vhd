-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.9, 5.3.2.2, 6.3, 6.5.7.2: the actual of a generic-mapped
-- package's formal generic type is a subtype indication like any other;
-- WORD_T is already index constrained, so the package instantiation is an
-- error. Vivado xsim 2025.2.1 also rejects it (VRFC 10-2904,
-- reported by xelab).
package vhdl_index_constraint_generic_type_package_actual_gp is
    generic (type data_t);
    constant k : integer := 1;
end package;

package vhdl_index_constraint_generic_type_package_actual_wp is
    subtype word_t is bit_vector(3 downto 0);
end package;

use work.vhdl_index_constraint_generic_type_package_actual_wp.all;
package vhdl_index_constraint_generic_type_package_actual is
    new work.vhdl_index_constraint_generic_type_package_actual_gp
    generic map (data_t => word_t(1 downto 0));
