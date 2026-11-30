-- fsim-expect-run: top=m45_run_check_string_subtype_conversion_length std=2008
-- fsim-expect-text: m45_run_check_string_subtype_conversion_length.vhd:22:5: fatal[FSIM-RUN-CHECK]: VHDL value length does not match the length of its target
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.6: a conversion to a constrained array subtype checks
-- "that for each element of the operand there is a matching element of the
-- target subtype". str4(c) of a 5-element array of CHARACTER fails where
-- the conversion is evaluated, in the `return` (F-K-V180). The length comes
-- from a signal, so no tool folds it. Vivado xsim 2025.2.1 (xelab
-- --rangecheck): "Array sizes do not match, left array has 4 elements,
-- right array has 5 elements".
entity m45_run_check_string_subtype_conversion_length is
end entity;
architecture a of m45_run_check_string_subtype_conversion_length is
  type chars is array (positive range <>) of character;
  subtype str4 is string(1 to 4);
  signal four : integer := 0;
  function f(x : integer) return string is
    variable c : chars(1 to x + 1) := (others => 'a');
  begin
    -- The conversion's own check, not the caller's.
    c(1) := 'b';
    return str4(c);
  end function;
begin
  four <= 4 after 1 ns;
  p : process
    variable s : string(1 to 4);
  begin
    wait for 2 ns;
    s := f(four);
    report "PASS";
    wait;
  end process;
end architecture;
