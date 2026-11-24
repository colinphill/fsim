-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.8.8: an array interface type has the ordering operators
-- only when it denotes a scalar array type; the element part of VEC is a
-- private incomplete type (5.8.2), so "<" has no interpretation.
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2019
package t54 is
  generic (type vec is array (natural range <>) of type is private);
  function smaller (l, r : vec) return boolean;
end package;
package body t54 is
  function smaller (l, r : vec) return boolean is
  begin
    return l < r;
  end function;
end package body;
