-- fsim: top=vhdl_case_choice_attribute_function_1993(sim) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 8.8, 7.4.1 e (2008 10.9, 9.4.2 f): a predefined attribute
-- that is a function, whose prefix is a locally static subtype and whose
-- actual parameter is locally static, is locally static, so T'POS(X),
-- T'VAL(X), T'SUCC(X), T'PRED(X), T'LEFTOF(X) and T'RIGHTOF(X) of an
-- enumeration or integer type with a literal actual are case choices.
-- Expected values from the LRM; not verified on a commercial simulator.
entity vhdl_case_choice_attribute_function_1993 is
end entity;

architecture sim of vhdl_case_choice_attribute_function_1993 is
  type colour is (red, green, blue);
  subtype small is integer range 0 to 9;

  function by_pos(i : natural) return colour is
  begin
    case i is
      when colour'pos(red) => return red;
      when colour'pos(green) => return green;
      when colour'pos(blue) => return blue;
      when others => return red;
    end case;
  end function;

  function by_val(c : colour) return natural is
  begin
    case c is
      when colour'val(0) => return 10;
      when colour'succ(red) => return 11;
      when colour'rightof(green) => return 12;
    end case;
  end function;

  function by_small(i : integer) return natural is
  begin
    case i is
      when small'pred(3) => return 2;
      when small'leftof(5) => return 4;
      when small'val(7) => return 7;
      when others => return 0;
    end case;
  end function;
begin
  process is
  begin
    assert by_pos(0) = red severity failure;
    assert by_pos(2) = blue severity failure;
    assert by_val(red) = 10 severity failure;
    assert by_val(green) = 11 severity failure;
    assert by_val(blue) = 12 severity failure;
    assert by_small(2) = 2 severity failure;
    assert by_small(4) = 4 severity failure;
    assert by_small(7) = 7 severity failure;
    assert by_small(5) = 0 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
