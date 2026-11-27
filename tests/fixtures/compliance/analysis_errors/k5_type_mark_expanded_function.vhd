-- fsim-expect: FSIM-VHDL-NAME-006 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.3, 8.3: the expanded name used as the type mark of the
-- signal X denotes a function of package P, not a type or subtype.
package k5_type_mark_expanded_function_p is
  function f return integer;
end package;

package body k5_type_mark_expanded_function_p is
  function f return integer is
  begin
    return 1;
  end function;
end package body;

entity k5_type_mark_expanded_function is
end entity;

architecture a of k5_type_mark_expanded_function is
  signal x : work.k5_type_mark_expanded_function_p.f;
begin
end architecture;
