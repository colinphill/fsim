-- fsim-expect: FSIM-ELAB-HIR-001 top=bf_vhdl_nested_out_formal_runtime_attribute_range std=2008
-- fsim-expect-text: cannot evaluate the dynamic enumeration range of VHDL out formal 'o'
-- SPDX-License-Identifier: Apache-2.0
-- An unassigned out formal starts at the left bound of its subtype (IEEE
-- 1076-2008 6.4.2.3, 14.6 b) 5)): a BIT range given by 'RANGE of an array
-- whose bound is the enclosing function's formal is known only when the
-- procedure is elaborated in each call; until such ranges are captured it
-- is an error, never BIT'LEFT.
entity bf_vhdl_nested_out_formal_runtime_attribute_range is
end entity;

architecture sim of bf_vhdl_nested_out_formal_runtime_attribute_range is
  type ia is array (bit range <>) of integer;
  function f(c : bit) return bit is
    variable la : ia(c to '1');
    procedure np(o : out bit range la'range) is
    begin
    end procedure;
    variable v : bit := '0';
  begin
    np(v);
    return v;
  end function;
begin
  process
  begin
    report bit'image(f('1'));
    wait;
  end process;
end architecture;
