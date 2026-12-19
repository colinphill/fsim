-- fsim-expect: FSIM-ELAB-HIR-001 top=bf_vhdl_nested_out_formal_dynamic_enumeration_range std=2008
-- fsim-expect-text: cannot evaluate the dynamic enumeration range of VHDL out formal 'o'
-- SPDX-License-Identifier: Apache-2.0
-- An out formal of a procedure declared in a function, whose enumeration
-- range names the function's formal, starts at that range's left bound
-- (IEEE 1076-2008 14.4.2, 6.4.2.3, 14.6 b) 5)): not supported yet, so an
-- error rather than the base type's LEFT (R59-3).
entity bf_vhdl_nested_out_formal_dynamic_enumeration_range is
end entity;

architecture sim of bf_vhdl_nested_out_formal_dynamic_enumeration_range is
  type col is (red, green, blue, black, white);
  function f(c : col) return col is
    variable v : col := white;
    procedure q(o : out col range c to white) is
    begin
    end procedure;
  begin
    q(v);
    return v;
  end function;
begin
  process
  begin
    report col'image(f(green));
    wait;
  end process;
end architecture;
