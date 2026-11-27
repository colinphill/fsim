-- fsim-expect: FSIM-ELAB-VHBODY-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.1: a subprogram declared in a declarative part has its
-- body in the same declarative part; Q, declared in the body of a package
-- that is itself declared in a package body, has none.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3724).
package e5_nested_package_body_subprogram_without_body is
  procedure x;
end package;

package body e5_nested_package_body_subprogram_without_body is
  package inner is
    procedure run;
  end package inner;
  package body inner is
    procedure q;
    procedure run is
    begin
      null;
    end procedure;
  end package body inner;
  procedure x is
  begin
    inner.run;
  end procedure;
end package body;
