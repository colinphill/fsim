-- fsim-expect: FSIM-FE-VHDECL-004 std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.8, 4.10: an uninstantiated subprogram declared in a
-- package declaration has its body in the package body, as a subprogram
-- has; the package body declares none for pick.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3724).
package e5_package_generic_subprogram_without_body is
  function pick generic (type tt) parameter (x : tt) return tt;
  function one return integer;
end package;

package body e5_package_generic_subprogram_without_body is
  function one return integer is
  begin
    return 1;
  end function;
end package body;
