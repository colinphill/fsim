-- fsim-expect: FSIM-FE-VHDECL-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.8: a deferred constant of a package declared in a package
-- body has its full declaration in that package's body; here the nested
-- body omits it. The body is the one analysis linked to the package.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3256).
package e5_nested_package_deferred_constant is
  procedure x;
end package;

package body e5_nested_package_deferred_constant is
  package inner is
    constant c : integer;
  end package inner;
  package body inner is
  end package body inner;
  procedure x is
  begin
    report integer'image(inner.c);
  end procedure;
end package body;
