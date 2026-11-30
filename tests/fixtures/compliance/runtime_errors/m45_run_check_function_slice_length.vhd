-- fsim-expect-run: top=m45_run_check_function_slice_length std=2008
-- fsim-expect-text: m45_run_check_function_slice_length.vhd:27:5: fatal[FSIM-RUN-CHECK]: VHDL value length does not match the length of its target; process 'm45_run_check_function_slice_length.p'
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1, 8.5: the function returns a slice of 5
-- elements and the target v has 4, an error when the assignment executes;
-- the slice's bounds are inside b's, so `return b(1 to x);` checks nothing
-- that fails. FSIM-RUN-CHECK names the assignment that makes the call
-- (F-K-V178), whatever form the returned value has. The length comes from a
-- signal, so no tool folds it. Vivado xsim 2025.2.1 (xelab --rangecheck):
-- "Array sizes do not match, left array has 4 elements, right array has 5
-- elements".
entity m45_run_check_function_slice_length is
end entity;
architecture a of m45_run_check_function_slice_length is
  signal five : integer := 0;
  function f(x : integer) return bit_vector is
    variable b : bit_vector(1 to 8);
  begin
    return b(1 to x);
  end function;
begin
  five <= 5 after 1 ns;
  p : process
    variable v : bit_vector(3 downto 0);
  begin
    wait for 2 ns;
    v := f(five);
    report "PASS";
    wait;
  end process;
end architecture;
