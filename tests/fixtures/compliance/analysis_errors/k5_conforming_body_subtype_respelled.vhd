-- fsim-expect: FSIM-FE-VHDECL-004 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.10: the body of a package subprogram whose parameter is
-- written through a subtype declared as the declaration's subtype (6.3)
-- has a different sequence of lexical elements, so it does not conform;
-- the package subprogram then has no body (4.7).
package k5_cr_pkg is
  subtype word is integer range 0 to 1000;
  subtype same_word is word;
  function twice (n : word) return word;
end package;
package body k5_cr_pkg is
  function twice (n : same_word) return word is
  begin
    return n * 2;
  end function;
end package body;
