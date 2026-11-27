-- fsim-expect: FSIM-ELAB-VHBODY-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.1, 4.10: a subprogram declared in a package body has a
-- body there whose profile conforms; Q(INTEGER) has none: the body of
-- Q(BIT), another overload (12.3), does not complete it.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3724).
package e5_package_body_overload_without_body is
  procedure run;
end package;

package body e5_package_body_overload_without_body is
  procedure q(x : integer);
  procedure q(x : bit) is
  begin
    null;
  end procedure;
  procedure run is
  begin
    q('1');
  end procedure;
end package body;
