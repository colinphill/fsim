-- fsim-expect-run: top=m45_run_check_function_constrained_length std=2008
-- fsim-expect-text: m45_run_check_function_constrained_length.vhd:23:5: fatal[FSIM-RUN-CHECK]
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.13: "the expression ... is first evaluated and
-- converted to the result subtype ... An error occurs at the place of the
-- return statement if the conversion fails." The return type nibble is
-- constrained, so the 5-element value fails its conversion (9.3.6) at
-- `return b;` itself, not at the assignment that makes the call (contrast
-- F-K-V178, where an unconstrained return type leaves the check to the
-- assignment). The length comes from a signal, so no tool folds it. Vivado
-- xsim 2025.2.1 (xelab --rangecheck) makes no check here and prints PASS,
-- contrary to 10.13; fsim follows the LRM.
entity m45_run_check_function_constrained_length is
end entity;
architecture a of m45_run_check_function_constrained_length is
  subtype nibble is bit_vector(3 downto 0);
  signal five : integer := 0;
  function f(x : integer) return nibble is
    variable b : bit_vector(1 to x);
  begin
    b := (others => '1');
    -- the failing conversion
    return b;
  end function;
begin
  five <= 5 after 1 ns;
  p : process
    variable v : nibble;
  begin
    wait for 2 ns;
    v := f(five);
    report "PASS";
    wait;
  end process;
end architecture;
