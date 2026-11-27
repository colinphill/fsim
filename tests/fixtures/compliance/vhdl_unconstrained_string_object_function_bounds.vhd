-- fsim: top=vhdl_unconstrained_string_object_function_bounds(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.2: a constant of the unconstrained subtype STRING
-- takes the index range of its initial value;
-- a function's STRING result has the bounds of the value its return
-- statement gives (10.13), here 5 downto 2, not 1 to its length. 'IMAGE
-- results are indexed from 1 (16.2). Values verified on Vivado xsim
-- 2025.2.1.
entity vhdl_unconstrained_string_object_function_bounds is
end entity;

architecture test of vhdl_unconstrained_string_object_function_bounds is
  function f return string is
    variable r : string(5 downto 2) := "abcd";
  begin
    return r;
  end function;
begin
  process
    constant c : string := f;
    constant d : string := integer'image(42);
  begin
    assert c'left = 5 and c'right = 2 and not c'ascending
      report "c bounds " & integer'image(c'left) & " " & integer'image(c'right)
      severity failure;
    assert c(5) = 'a' and c(2) = 'd' and c = "abcd"
      report "c elements" severity failure;
    for i in c'range loop
      assert c(i) = character'val(character'pos('a') + 5 - i)
        report "c(" & integer'image(i) & ") = " & c(i) severity failure;
    end loop;
    assert d'left = 1 and d'right = 2 and d(1) = '4'
      report "d bounds" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
