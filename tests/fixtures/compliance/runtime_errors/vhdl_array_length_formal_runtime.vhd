-- fsim-expect-run: top=vhdl_array_length_formal_runtime std=2008
-- fsim-expect-text: VHDL value length does not match the length of its target
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.4.3, 10.6.2.1: the length of an unconstrained formal is
-- not static, so the assignment of the 3-element actual to the
-- BIT_VECTOR(3 downto 0) variable fails when the statement runs, never
-- resized. Vivado xsim 2025.2.1 rejects this design at elaboration instead
-- (VRFC 10-666: it propagates the static actual into the procedure), and
-- accepts it when the assignment is guarded by `if now > 1 ms`.
entity vhdl_array_length_formal_runtime is
end entity;

architecture sim of vhdl_array_length_formal_runtime is
  procedure copy(x : bit_vector) is
    variable v : bit_vector(3 downto 0);
  begin
    v := x;
    report "v=" & to_string(v);
  end procedure;
begin
  p : process is
  begin
    copy("101");
    wait;
  end process;
end architecture;
