-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.8.8: concatenation is implicitly defined only for an
-- array interface type that denotes a one-dimensional array; MATRIX has
-- two index parts.
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2019
package t55 is
  generic (type matrix is array (natural range <>, natural range <>) of type is (<>));
  function joined (l, r : matrix) return matrix;
end package;
package body t55 is
  function joined (l, r : matrix) return matrix is
  begin
    return l & r;
  end function;
end package body;
