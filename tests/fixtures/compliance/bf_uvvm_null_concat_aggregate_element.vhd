-- fsim: top=bf_uvvm_null_concat_aggregate_element(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.5: a concatenation whose left operand is a null array
-- ("") and whose right operand is an element is the one-element array of
-- that element; further concatenations extend it. As an element of an array
-- aggregate (9.3.3.3) it has the aggregate's element subtype as context.
-- UVVM adaptations_pkg: C_MSG_ID_INDENT, `others => "" & NUL & NUL & NUL & NUL`.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_null_concat_aggregate_element_p is
  type t_id is (ID_A, ID_B, ID_C);
  type t_indent is array (t_id'left to t_id'right) of string(1 to 4);
  constant C_INDENT : t_indent := (
    ID_A   => "  ..",
    ID_B   => "->" & NUL & NUL,
    others => "" & NUL & NUL & NUL & NUL
  );
end package;

use work.bf_uvvm_null_concat_aggregate_element_p.all;
entity bf_uvvm_null_concat_aggregate_element is
end entity;

architecture t of bf_uvvm_null_concat_aggregate_element is
  type t_pair is array (0 to 1) of string(1 to 2);
begin
  process
    variable v : t_pair;
  begin
    assert C_INDENT(ID_A) = "  .." and C_INDENT(ID_B) = "->" & NUL & NUL
      report "FAIL: named elements" severity failure;
    assert C_INDENT(ID_C) = (1 to 4 => NUL) report "FAIL: others element" severity failure;
    v := (0 => "ab", others => "" & 'x' & NUL);
    assert v(1)(1) = 'x' and v(1)(2) = NUL report "FAIL: process aggregate" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
