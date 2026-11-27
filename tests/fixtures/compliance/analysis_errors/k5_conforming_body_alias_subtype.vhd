-- fsim-expect: FSIM-FE-VHDECL-004 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.10: a subprogram body conforms to its declaration only
-- when both specifications are the same sequence of lexical elements
-- (apart from a numeric literal of the same value and a simple name
-- replaced by an expanded name of the same declaration). The bodies of the
-- uninstantiated subprograms below write their parameter and result
-- subtypes through an alias of the subtype (6.6.2) and through a subtype
-- declared as that subtype (6.3): the same subtype, but different lexical
-- elements, so neither body conforms and the package body is rejected
-- when it is analyzed.
package k5_cb_pkg is
  subtype word is integer range 0 to 1000;
  subtype same_word is word;
  alias word_alias is word;
  function bump generic (type T) parameter (x : T; n : word) return word;
  procedure store generic (type T)
    parameter (x : in T; n : in word; variable r : out word);
end package;
package body k5_cb_pkg is
  function bump generic (type T) parameter (x : T; n : word_alias)
    return same_word is
  begin
    return n + 1;
  end function;
  procedure store generic (type T)
    parameter (x : in T; n : in same_word; variable r : out word_alias) is
  begin
    r := n * 2;
  end procedure;
end package body;
