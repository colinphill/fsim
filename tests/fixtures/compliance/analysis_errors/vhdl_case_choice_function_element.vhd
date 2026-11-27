-- fsim-expect: FSIM-ELAB-VHDLCASE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.9, 9.4.2 p): a selected name is locally static only when
-- its prefix is; F.X selects an element of the value of a call of the user
-- function F, which is not locally static.
entity vhdl_case_choice_function_element is
end entity;

architecture a of vhdl_case_choice_function_element is
  type rec is record
    x : integer;
  end record;
  function f return rec is
  begin
    return (x => 3);
  end function;
  signal s : integer := 3;
begin
  process
  begin
    case s is
      when f.x => null;
      when others => null;
    end case;
    wait;
  end process;
end architecture;
