-- fsim: top=vhdl_string_variable_call_bounds_return(sim) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.4.2.4: a variable of an unconstrained STRING subtype
-- takes the index range of its initial value, here the result of a call of
-- a function with a body (4.2.1: a result has the bounds of the value
-- returned); 10.12 (2019 sequential block statement in a case alternative of
-- an impure function); 4.2.2.2: an unconstrained STRING formal takes the
-- bounds of its actual, the result of such a function that returns the
-- variable, also through a function whose local takes the formal's index
-- range (5.3.2.2). Expected values from the LRM; not verified on another simulator.
entity vhdl_string_variable_call_bounds_return is
end entity;

architecture sim of vhdl_string_variable_call_bounds_return is
  impure function show(n : integer) return string is
    impure function image(x : integer) return string is
    begin
      return integer'image(x);
    end function;
    impure function placed(x : integer) return string is
      variable t : string(5 to 6) := "ab";
    begin
      return t;
    end function;
    impure function reversed(x : integer) return string is
      variable t : string(3 downto 2) := "cd";
    begin
      return t;
    end function;
  begin
    case n is
      when 42 =>
        block
          variable s : string := image(n);
        begin
          return s;
        end block;
      when 5 =>
        block
          variable s : string := placed(n);
        begin
          return s;
        end block;
      when 3 =>
        block
          variable s : string := reversed(n);
        begin
          s(2) := 'e';
          return s;
        end block;
      when others =>
        return "(" & image(n) & ")";
    end case;
  end function;

  -- 5.3.2.2: R has the index range of S, which a call result gives.
  function copy(s : string) return string is
    variable r : string(s'range);
  begin
    for i in s'range loop
      r(i) := s(i);
    end loop;
    return r;
  end function;

  procedure check(constant got : in string; constant expected : in string;
                  constant left : in integer; constant ascending : in boolean) is
  begin
    assert got = expected
      report "got """ & got & """ expected """ & expected & """" severity failure;
    assert got'left = left
      report "got'left " & integer'image(got'left) severity failure;
    assert got'ascending = ascending severity failure;
  end procedure;
begin
  process
  begin
    check(show(42), "42", 1, true);
    check(show(7), "(7)", 1, true);
    check(show(5), "ab", 5, true);
    check(show(3), "ce", 3, false);
    check(copy(show(7)), "(7)", 1, true);
    check(copy(show(5)), "ab", 5, true);
    check(copy(show(3)), "ce", 3, false);
    report "PASS";
    wait;
  end process;
end architecture;
