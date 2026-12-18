-- fsim-expect-run: top=bf_vhdl_qualified_standard_subtype_runtime_slice_length std=2008
-- fsim-expect-text: does not match
-- SPDX-License-Identifier: Apache-2.0
-- Two subtypes of BIT_VECTOR are of one type: a slice of an object of one
-- qualified by a constrained subtype of the other is legal (9.3.5), and
-- converted to that subtype: of equal length it is assigned, of another
-- length it is the run-time length error.
entity bf_vhdl_qualified_standard_subtype_runtime_slice_length is
end entity;

architecture sim of bf_vhdl_qualified_standard_subtype_runtime_slice_length is
  subtype T is bit_vector;
  subtype T24 is bit_vector(2 to 4);
begin
  process
    variable v8 : T(1 to 8) := "10110100";
    variable r : T24;
    variable k : integer := 2;
    variable m : integer := 4;
  begin
    r := T24'(v8(k to m));
    assert r = "011" report "FAIL: equal length value" severity error;
    m := 3;
    r := T24'(v8(k to m));
    report "FAIL: no length error" severity error;
    wait;
  end process;
end architecture;
