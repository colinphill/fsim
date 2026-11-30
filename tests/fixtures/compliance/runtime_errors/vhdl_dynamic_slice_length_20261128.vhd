-- fsim-expect-run: top=vhdl_dynamic_slice_length_20261128 std=2008
-- fsim-expect-text: VHDL value length does not match the length of its target
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5, 10.6.2.1: the slice v(n downto 0) with the variable
-- n = 5 has 6 elements, the target w 4: a length mismatch, reported as one
-- when the assignment runs (n is no static expression, 9.4). Vivado xsim
-- 2025.2.1 rejects the design at elaboration instead (VRFC 10-666
-- expression has 6 elements; expected 4: it propagates the variable's
-- initial value).
entity vhdl_dynamic_slice_length_20261128 is
end entity;

architecture sim of vhdl_dynamic_slice_length_20261128 is
begin
  process is
    variable v : bit_vector(7 downto 0) := (others => '0');
    variable w : bit_vector(3 downto 0);
    variable n : integer := 5;
  begin
    w := v(n downto 0);
    report to_string(w);
    report "PASS";
    wait;
  end process;
end architecture;
