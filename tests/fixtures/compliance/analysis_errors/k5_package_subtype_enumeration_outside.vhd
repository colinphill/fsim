-- fsim-expect: FSIM-ELAB-VHENUMRANGE-003 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.2.1, 5.3.2: a range constraint compatible with the
-- subtype it constrains; IDLE is outside ACTIVE_T. Decided when the
-- package is analyzed, whether or not an object uses the subtype.
package k5_package_enum_types is
  type state_t is (idle, load, running, done);
  subtype active_t is state_t range load to done;
  subtype outside_t is active_t range idle to running;
end package;
