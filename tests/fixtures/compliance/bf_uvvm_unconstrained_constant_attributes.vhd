-- fsim: top=bf_uvvm_unconstrained_constant_attributes(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 16.2.3: a constant of an unconstrained array type
-- takes the index range of its value, so 'LENGTH, 'LEFT, 'RIGHT, 'HIGH and
-- 'LOW of it are known when the package is elaborated, in declaration order
-- (14.4.2). UVVM adaptations_pkg: C_LOG_PREFIX_WIDTH := C_LOG_PREFIX'length
-- with C_LOG_PREFIX : string := "UVVM: ". STRING's index subtype is POSITIVE
-- (a positional value starts at 1), INTEGER_VECTOR's NATURAL (at 0; 9.3.3.3).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_unconstrained_constant_attributes_p is
  constant C_PREFIX       : string  := "UVVM: ";
  constant C_PREFIX_WIDTH : natural := C_PREFIX'length;
  constant C_LINE_WIDTH   : natural := 175;
  constant C_INFO_WIDTH   : natural := C_LINE_WIDTH - C_PREFIX_WIDTH;
  constant C_PREFIX_HIGH  : positive := C_PREFIX'high;
  constant C_PREFIX_LOW   : positive := C_PREFIX'low;
  constant C_NUMS         : integer_vector := (4, 5, 6, 7);
  constant C_NUMS_LENGTH  : natural := C_NUMS'length;
  constant C_NUMS_RIGHT   : natural := C_NUMS'right;
  constant C_NUMS_HIGH    : natural := C_NUMS'high;
  constant C_FLAGS        : boolean_vector := (true, false, true);
  constant C_FLAGS_LENGTH : natural := C_FLAGS'length;
end package;

use work.bf_uvvm_unconstrained_constant_attributes_p.all;
entity bf_uvvm_unconstrained_constant_attributes is
end entity;

architecture t of bf_uvvm_unconstrained_constant_attributes is
begin
  process
  begin
    assert C_PREFIX_WIDTH = 6 and C_INFO_WIDTH = 169
      report "FAIL: STRING 'length" severity failure;
    assert C_PREFIX_HIGH = 6 and C_PREFIX_LOW = 1
      report "FAIL: STRING 'high/'low" severity failure;
    assert C_NUMS_LENGTH = 4 and C_NUMS_RIGHT = 3 and C_NUMS_HIGH = 3
      report "FAIL: INTEGER_VECTOR attributes" severity failure;
    assert C_FLAGS_LENGTH = 3 report "FAIL: BOOLEAN_VECTOR 'length" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
