-- fsim-expect: FSIM-FE-VHDECL-004 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.8, 4.10: each subprogram a package declares has a
-- conforming body in its package body; the body of a package declared in a
-- package body omits the body of OTHER.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3724).
package e5_nested_package_subprogram_body_missing is
  procedure x;
end package;

package body e5_nested_package_subprogram_body_missing is
  package inner is
    procedure run;
    procedure other;
  end package inner;
  package body inner is
    procedure run is
    begin
    end procedure;
  end package body inner;
  procedure x is
  begin
    inner.run;
  end procedure;
end package body;
