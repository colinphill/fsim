-- fsim: top=vhdl_string_left_bound_elaborated(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.1, 5.3.2.2: the index constraint `n to n + 3` of a
-- STRING variable is evaluated when its declaration is elaborated; a later
-- assignment to n does not change the variable's index range. Values
-- verified on Vivado xsim 2025.2.1.
entity vhdl_string_left_bound_elaborated is
end entity;

architecture test of vhdl_string_left_bound_elaborated is
  procedure p(k : integer) is
    variable n : integer := k;
    variable s : string(n to n + 3) := "abcd";
    variable count : integer := 0;
  begin
    n := 100;
    assert s'left = 2 and s'right = 5 and s(k + 1) = 'b'
      report "s bounds " & integer'image(s'left) & " " & integer'image(s'right)
      severity failure;
    for i in s'range loop
      assert s(i) = character'val(character'pos('a') + i - 2)
        report "s(" & integer'image(i) & ")" severity failure;
      count := count + 1;
    end loop;
    assert count = 4 severity failure;
  end procedure;
begin
  process
    variable n : integer := 5;
    variable s : string(n to n + 3) := "wxyz";
  begin
    n := 0;
    assert s'left = 5 and s(6) = 'x'
      report "process s'left " & integer'image(s'left) severity failure;
    s(8) := 'q';
    assert s = "wxyq" report "s = " & s severity failure;
    p(2);
    report "PASS";
    wait;
  end process;
end architecture;
