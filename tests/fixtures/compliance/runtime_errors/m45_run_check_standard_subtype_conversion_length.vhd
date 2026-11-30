-- fsim-expect-run: top=m45_run_check_standard_subtype_conversion_length std=2008
-- fsim-expect-text: m45_run_check_standard_subtype_conversion_length.vhd:20:5: fatal[FSIM-RUN-CHECK]: VHDL array length 5 does not match its target's length
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.6: a conversion to a constrained subtype of a
-- STD.STANDARD array type checks that each element of the operand has a
-- matching element of the subtype. b4(u) of a 5-element array fails where
-- the conversion is evaluated, in the `return` (F-K-V180). The length comes
-- from a signal, so no tool folds it. Vivado xsim 2025.2.1 (xelab
-- --rangecheck): "Array sizes do not match, left array has 4 elements,
-- right array has 5 elements".
entity m45_run_check_standard_subtype_conversion_length is
end entity;
architecture a of m45_run_check_standard_subtype_conversion_length is
  type bits is array (natural range <>) of bit;
  subtype b4 is bit_vector(1 to 4);
  signal four : integer := 0;
  function f(x : integer) return bit_vector is
    variable u : bits(1 to x + 1) := (others => '1');
  begin
    return b4(u);
  end function;
begin
  four <= 4 after 1 ns;
  p : process
    variable v : bit_vector(1 to 4);
  begin
    wait for 2 ns;
    v := f(four);
    report "PASS";
    wait;
  end process;
end architecture;
