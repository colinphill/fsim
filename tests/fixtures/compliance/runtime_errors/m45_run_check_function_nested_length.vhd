-- fsim-expect-run: top=m45_run_check_function_nested_length std=2008
-- fsim-expect-text: m45_run_check_function_nested_length.vhd:30:5: fatal[FSIM-RUN-CHECK]: VHDL array length 5 does not match its target's length; process 'm45_run_check_function_nested_length.p'
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1, 4.2.1: g returns the value f returns, 5
-- elements; g's result type is unconstrained, so neither `return` checks a
-- length, and the target v has 4, an error when the assignment executes.
-- FSIM-RUN-CHECK names the assignment that makes the outer call (F-K-V178).
-- The length comes from a signal, so no tool folds it. Vivado xsim 2025.2.1
-- (xelab --rangecheck): "Array sizes do not match, left array has 4
-- elements, right array has 5 elements".
entity m45_run_check_function_nested_length is
end entity;
architecture a of m45_run_check_function_nested_length is
  signal five : integer := 0;
  function f(x : integer) return bit_vector is
    variable b : bit_vector(1 to x);
  begin
    return b;
  end function;
  function g(x : integer) return bit_vector is
  begin
    return f(x);
  end function;
begin
  five <= 5 after 1 ns;
  p : process
    variable v : bit_vector(3 downto 0);
  begin
    wait for 2 ns;
    v := g(five);
    report "PASS";
    wait;
  end process;
end architecture;
