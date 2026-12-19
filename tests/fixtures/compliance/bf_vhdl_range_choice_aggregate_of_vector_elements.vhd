-- fsim: top=bf_vhdl_range_choice_aggregate_of_vector_elements(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An aggregate whose choice is x'RANGE (or 'REVERSE_RANGE) of an
-- unconstrained formal has one element for each index of x's range (IEEE
-- 1076-2008 9.3.3.3, 16.2.3), also when the element is itself an array:
-- as an initializer and in an assignment of a local sized by x.
entity bf_vhdl_range_choice_aggregate_of_vector_elements is
end entity;

architecture sim of bf_vhdl_range_choice_aggregate_of_vector_elements is
  type sv is array (natural range <>) of bit_vector(3 downto 0);
  type iv is array (natural range <>) of integer;
  type av is array (natural range <>) of iv(0 to 1);
  function init(x : sv) return sv is
    variable r : sv(x'range) := (x'range => "1010");
  begin
    return r;
  end function;
  function assign(x : sv) return sv is
    variable r : sv(x'range);
  begin
    r := (x'reverse_range => x(x'left));
    return r;
  end function;
  function pairs(x : av) return av is
    constant r : av(x'range) := (x'range => (7, 9));
  begin
    return r;
  end function;
begin
  process
    variable w : sv(2 to 4) := (x"1", x"2", x"3");
    variable a : av(5 downto 4);
  begin
    w := init(w);
    assert w = (x"a", x"a", x"a") report "init" severity failure;
    w := (x"6", x"0", x"0");
    w := assign(w);
    assert w = (x"6", x"6", x"6") report "assign" severity failure;
    a := pairs(a);
    assert a(5) = (7, 9) and a(4) = (7, 9) report "pairs" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
