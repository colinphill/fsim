-- fsim-expect-run: top=m45_run_check_function_conditional_length std=2019
-- fsim-expect-text: m45_run_check_function_conditional_length.vhd:33:5: fatal[FSIM-RUN-CHECK]
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1: f returns a conditional expression (IEEE 1076-2019 9.2.10) whose value is b: 5 elements, and the
-- target v has 4, an error when the assignment executes. FSIM-RUN-CHECK
-- names the assignment that makes the call, not `return` (F-K-V178).
-- The length comes from a signal, so no tool folds it. Vivado xsim
-- 2025.2.1 (xelab --rangecheck): "Array sizes do not match, left array
-- has 4 elements, right array has 5 elements".
entity m45_run_check_function_conditional_length is
end entity;
architecture a of m45_run_check_function_conditional_length is
  type word is array (natural range <>) of bit;
  type bits is array (natural range <>) of bit;
  signal four : integer := 0;
  function g(x : integer) return word is
    variable c : word(1 to x + 1);
  begin
    return c;
  end function;
  function f(x : integer) return word is
    variable b : word(1 to x + 1);
    variable u : bits(1 to x + 1);
  begin
    return b when x > 0 else b;
  end function;
begin
  four <= 4 after 1 ns;
  p : process
    variable v : word(3 downto 0);
  begin
    wait for 2 ns;
    v := f(four);
    report "PASS";
    wait;
  end process;
end architecture;
