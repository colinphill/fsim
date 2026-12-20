-- fsim: top=bf_vhdl_string_extremum_result_bounds std=2008
-- SPDX-License-Identifier: Apache-2.0
-- MAXIMUM and MINIMUM of two strings return one of them, with its own index range (IEEE 1076-2008 5.3.2.4,
-- 6.4.2.2): returned by a function, as the initial value of an architecture's constant, and as a generic's actual.
entity bf_vhdl_string_extremum_result_child is
  generic (text : string; left, right : integer);
end entity;

architecture test of bf_vhdl_string_extremum_result_child is
begin
  assert text'left = left and text'right = right
    report "generic " & integer'image(text'left) & " " & integer'image(text'right) severity failure;
end architecture;

entity bf_vhdl_string_extremum_result_bounds is
end entity;

architecture test of bf_vhdl_string_extremum_result_bounds is
  constant low : string(2 to 4) := "ell";
  constant high : string(7 downto 6) := "rl";
  constant greater : string := maximum(low, high);
  constant lesser : string := minimum(low, high);
  constant nested : string := minimum(maximum(low, high), high);

  function larger(a, b : string) return string is
  begin
    return maximum(a, b);
  end function;
  function clamp(a, b, c : string) return string is
  begin
    return minimum(maximum(a, b), c);
  end function;
  function through_constant(a, b : string) return string is
    constant chosen : string := maximum(a, b);
  begin
    return chosen;
  end function;
  function either(a, b : string) return string is
    variable other : string(1 to 2) := "zz";
  begin
    if a'length = 3 then
      return maximum(a, b);
    end if;
    return other;
  end function;

  constant from_call : string := larger(low, high);

  procedure check(name, value : string; left, right : integer; expected : string) is
  begin
    assert value'left = left and value'right = right and value = expected
      report name & " " & integer'image(value'left) & " " & integer'image(value'right) & " " & value
      severity failure;
  end procedure;
begin
  child : entity work.bf_vhdl_string_extremum_result_child
    generic map (text => maximum(low, high), left => 7, right => 6);

  process
    variable a : string(2 to 4) := "ell";
    variable b : string(7 downto 6) := "rl";
  begin
    check("greater", greater, 7, 6, "rl");
    check("lesser", lesser, 2, 4, "ell");
    check("nested", nested, 7, 6, "rl");
    check("from_call", from_call, 7, 6, "rl");
    check("larger of constants", larger(low, high), 7, 6, "rl");
    wait for 1 ns;
    check("larger", larger(a, b), 7, 6, "rl");
    check("larger swapped", larger(b, a), 7, 6, "rl");
    check("clamp", clamp(a, b, b), 7, 6, "rl");
    check("through_constant", through_constant(a, b), 7, 6, "rl");
    check("either", either(a, b), 7, 6, "rl");
    check("either other", either(b, a), 1, 2, "zz");
    a(2) := 'z';
    check("larger z", larger(a, b), 2, 4, "zll");
    check("clamp z", clamp(a, b, b), 7, 6, "rl");
    check("through_constant z", through_constant(a, b), 2, 4, "zll");
    assert larger(a, b)'left = 2 and larger(b, a)'right = 4 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
