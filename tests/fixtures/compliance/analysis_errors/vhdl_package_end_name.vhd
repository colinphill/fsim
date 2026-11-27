-- fsim-expect: FSIM-VHDL-SEM-123 std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 2.5: if a simple name appears at the end of a package
-- declaration, it repeats the package's simple name. `package bodyp is`
-- (vests tc3006) declares a package BODYP, whose end name P differs.
package p is
  constant x : real;
end p;

package bodyp is
  constant x1 : real := 1.0;
end p;
