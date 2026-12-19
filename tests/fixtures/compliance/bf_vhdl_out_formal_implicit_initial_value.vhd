-- fsim: top=bf_vhdl_out_formal_implicit_initial_value(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A scalar out variable formal passes by copy and starts at its implicit
-- initial value, its subtype's leftmost value (IEEE 1076-2008 4.2.2.1,
-- 14.6 b) 5), 6.4.2.3): a procedure that assigns nothing to it copies
-- T'LEFT back to the actual (integer'low, the left bound of a range or
-- enumeration subtype, 'X' for X01, 'U' for std_ulogic, NUL, time'low).
library ieee; use ieee.std_logic_1164.all;
entity bf_vhdl_out_formal_implicit_initial_value is end;
architecture sim of bf_vhdl_out_formal_implicit_initial_value is
  subtype small is integer range 3 to 9;
  subtype down is integer range 9 downto 4;
  type state is (s_a, s_b, s_c);
  subtype late is state range s_b to s_c;
  subtype half is real range 0.5 to 2.0;
  procedure p(n : in integer; o1 : out integer; o2 : out small; o3 : out boolean;
              o4 : out character; o5 : out late; o6 : out X01; o7 : out std_ulogic;
              o8 : out half; o9 : out down; o10 : out time) is
  begin
    if n = 1 then
      o1 := 7; o2 := 5; o3 := true; o4 := 'q'; o5 := s_c; o6 := '1'; o7 := '0'; o8 := 1.5; o9 := 6; o10 := 3 ns;
    end if;
  end procedure;
begin
  process
    variable o1 : integer := 42; variable o2 : small := 4; variable o3 : boolean := true;
    variable o4 : character := 'z'; variable o5 : late := s_c; variable o6 : X01 := '1';
    variable o7 : std_ulogic := '1'; variable o8 : half := 1.0; variable o9 : down := 5;
    variable o10 : time := 7 ns;
  begin
    p(1, o1, o2, o3, o4, o5, o6, o7, o8, o9, o10);
    assert o1 = 7 and o2 = 5 and o3 and o4 = 'q' and o5 = s_c and o6 = '1' and o7 = '0'
      and o8 = 1.5 and o9 = 6 and o10 = 3 ns report "assigned out formals" severity failure;
    p(0, o1, o2, o3, o4, o5, o6, o7, o8, o9, o10);
    report integer'image(o1) & " " & integer'image(o2) & " " & boolean'image(o3) & " "
      & integer'image(character'pos(o4)) & " " & state'image(o5) & " " & std_ulogic'image(o6) & " "
      & std_ulogic'image(o7) & " " & real'image(o8) & " " & integer'image(o9) & " " & time'image(o10);
    assert o1 = integer'low and o2 = 3 and not o3 and o4 = nul and o5 = s_b and o6 = 'X' and o7 = 'U'
      and o8 = 0.5 and o9 = 9 and o10 = time'low report "unassigned out formals" severity failure;
    report "PASS";
    wait;
  end process;
end;
