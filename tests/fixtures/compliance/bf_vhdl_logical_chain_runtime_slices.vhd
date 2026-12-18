-- fsim: top=bf_vhdl_logical_chain_runtime_slices(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A chain of logical operators over slices whose bounds only run time gives
-- (9.2.2, 8.5): each operand is lowered once (elaboration time grows with
-- the chain's length, not exponentially in it).
entity bf_vhdl_logical_chain_runtime_slices is end;
architecture sim of bf_vhdl_logical_chain_runtime_slices is
  signal b : bit_vector(1 to 64) := "1011010011101011101101001110101110110100111010111011010011101011";
  signal k : integer := 1; signal m : integer := 8;
begin
  process
    variable r : bit_vector(1 to 8);
  begin
    wait for 1 ns;
    r := b(k + 0 to m + 0) and b(k + 1 to m + 1) and b(k + 2 to m + 2) and b(k + 3 to m + 3) and b(k + 4 to m + 4) and b(k + 5 to m + 5) and b(k + 6 to m + 6) and b(k + 7 to m + 7) and b(k + 8 to m + 8) and b(k + 9 to m + 9) and b(k + 10 to m + 10) and b(k + 11 to m + 11) and b(k + 12 to m + 12) and b(k + 13 to m + 13) and b(k + 14 to m + 14) and b(k + 15 to m + 15) and b(k + 16 to m + 16) and b(k + 17 to m + 17) and b(k + 18 to m + 18) and b(k + 19 to m + 19) and b(k + 20 to m + 20) and b(k + 21 to m + 21) and b(k + 22 to m + 22) and b(k + 23 to m + 23) and b(k + 24 to m + 24) and b(k + 25 to m + 25) and b(k + 26 to m + 26) and b(k + 27 to m + 27) and b(k + 28 to m + 28) and b(k + 29 to m + 29) and b(k + 30 to m + 30) and b(k + 31 to m + 31) and b(k + 32 to m + 32) and b(k + 33 to m + 33) and b(k + 34 to m + 34) and b(k + 35 to m + 35) and b(k + 36 to m + 36) and b(k + 37 to m + 37) and b(k + 38 to m + 38) and b(k + 39 to m + 39);
    assert r = "00000000" report "and chain" severity failure;
    r := b(k + 0 to m + 0) xor b(k + 1 to m + 1) xor b(k + 2 to m + 2) xor b(k + 3 to m + 3) xor b(k + 4 to m + 4) xor b(k + 5 to m + 5) xor b(k + 6 to m + 6) xor b(k + 7 to m + 7) xor b(k + 8 to m + 8) xor b(k + 9 to m + 9) xor b(k + 10 to m + 10) xor b(k + 11 to m + 11) xor b(k + 12 to m + 12) xor b(k + 13 to m + 13) xor b(k + 14 to m + 14) xor b(k + 15 to m + 15) xor b(k + 16 to m + 16) xor b(k + 17 to m + 17) xor b(k + 18 to m + 18) xor b(k + 19 to m + 19) xor b(k + 20 to m + 20) xor b(k + 21 to m + 21) xor b(k + 22 to m + 22) xor b(k + 23 to m + 23) xor b(k + 24 to m + 24) xor b(k + 25 to m + 25) xor b(k + 26 to m + 26) xor b(k + 27 to m + 27) xor b(k + 28 to m + 28) xor b(k + 29 to m + 29) xor b(k + 30 to m + 30) xor b(k + 31 to m + 31) xor b(k + 32 to m + 32) xor b(k + 33 to m + 33) xor b(k + 34 to m + 34) xor b(k + 35 to m + 35) xor b(k + 36 to m + 36) xor b(k + 37 to m + 37) xor b(k + 38 to m + 38) xor b(k + 39 to m + 39);
    assert r = "00110101" report "xor chain" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
