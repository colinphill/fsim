-- fsim: top=bf_vhdl_concatenation_constant_range(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.5, 5.3.2.2: an unconstrained constant initialized by a
-- concatenation has the concatenation's index range, from the index subtype
-- of its type; objects declared with that range (elaborated before the
-- process runs) get it too.
entity bf_vhdl_concatenation_constant_range is
end entity;

architecture sim of bf_vhdl_concatenation_constant_range is
  constant A : bit_vector(7 downto 4) := "1010";
  constant N : bit_vector(3 to 2) := "";
  constant S : string(5 to 7) := "abc";
  constant BC : bit_vector := "10" & "01" & '1';
  constant C1 : bit_vector := A & "1";
  constant C2 : bit_vector := N & "01";
  constant C3 : string := S & "de";
  constant C4 : bit_vector := '1' & A;
  constant BC_L : integer := BC'left;
  constant C1_L : integer := C1'left;
  constant C1_R : integer := C1'right;
  constant C4_L : integer := C4'left;
  -- A constant initialized by another such constant has its bounds.
  constant C5 : bit_vector := BC;
  constant C5_L : integer := C5'left;
  signal s5 : bit_vector(C5'range);
  signal sbc : bit_vector(BC'range);
  signal s1 : bit_vector(C1'range);
  signal s3 : string(C3'range);
begin
  process
  begin
    assert BC'left = 0 and BC'right = 4 and BC_L = 0 report "BC" severity failure;
    assert sbc'left = 0 and sbc'right = 4 and sbc'length = 5 report "sbc" severity failure;
    assert C1'left = 0 and C1'right = 4 and C1_L = 0 and C1_R = 4 report "C1" severity failure;
    assert s1'left = 0 and s1'right = 4 report "s1" severity failure;
    assert C2'left = 0 and C2'right = 1 report "C2" severity failure;
    assert C3'left = 1 and C3'right = 5 and s3'left = 1 and s3'right = 5 report "C3" severity failure;
    assert C4'left = 0 and C4'right = 4 and C4_L = 0 report "C4" severity failure;
    assert C5'left = 0 and C5'right = 4 and C5_L = 0 and s5'left = 0 and s5'right = 4
      report "C5" severity failure;
    assert BC = "10011" and C1 = "10101" and C4 = "11010" and C5 = BC report "values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
