-- fsim: top=bf_vhdl_concatenation_constant_range(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.5, 5.3.2.2: an unconstrained constant initialized by a
-- concatenation has the concatenation's index range, from the index subtype
-- of its type; objects declared with that range (elaborated before the
-- process runs) get it too. A predefined logical operation has its (left)
-- operand's index range (9.2.2), so `not (A & B)` has the concatenation's,
-- and `"1111" and A` the literal's (the left operand's, never the right
-- one's). IEEE.NUMERIC_STD's "not" returns L'LENGTH - 1 downto 0.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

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
  constant L1 : bit_vector := not (A & "01");
  constant L2 : bit_vector := ("10" & "01") xor A;
  constant L3 : bit_vector := A and ("00" & "11");
  constant L4 : bit_vector := not "0101";
  constant L5 : bit_vector := not BC;
  constant L6 : std_logic_vector := not ("10" & "01");
  constant L1_L : integer := L1'left;
  constant L1_A : boolean := L1'ascending;
  signal sl1 : bit_vector(L1'range);
  function f3to6(v : bit_vector) return bit_vector is
    variable r : bit_vector(3 to 6);
  begin
    r := v;
    return r;
  end function;
  constant L7 : bit_vector := "1111" and A;
  constant L8 : bit_vector := f3to6(A) and A;
  constant L7_L : integer := L7'left;
  signal sl7 : bit_vector(L7'range);
  signal sl8 : bit_vector(L8'range);
  constant U1 : unsigned := not to_unsigned(1, 8);
  signal su1 : unsigned(U1'range);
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
    assert L1'left = 0 and L1'right = 5 and L1'ascending and L1_L = 0 and L1_A
      and sl1'left = 0 and sl1'right = 5 report "L1" severity failure;
    assert L2'left = 0 and L2'right = 3 and L2'ascending report "L2" severity failure;
    assert L3'left = 7 and L3'right = 4 and not L3'ascending report "L3" severity failure;
    assert L4'left = 0 and L4'right = 3 and L4'ascending report "L4" severity failure;
    assert L5'left = 0 and L5'right = 4 and L5'ascending report "L5" severity failure;
    -- (STD_LOGIC_1164's "not" is a function: its result is 1 to the length.)
    assert L6'left = 1 and L6'right = 4 and L6'ascending report "L6" severity failure;
    assert L7'left = 0 and L7'right = 3 and L7'ascending and L7_L = 0
      and sl7'left = 0 and sl7'right = 3 and sl7'ascending and sl7'length = 4
      report "L7" severity failure;
    assert sl8'left = 3 and sl8'right = 6 and sl8'ascending and sl8'length = 4
      report "L8" severity failure;
    assert U1'left = 7 and U1'right = 0 and not U1'ascending and U1(U1'high) = '1'
      and U1(U1'low) = '0' and su1'length = 8 report "U1" severity failure;
    assert L1 = "010110" and L2 = "0011" and L3 = "0010" and L4 = "1010" and L5 = "01100"
      and L6 = "0110" report "logical values" severity failure;
    assert BC = "10011" and C1 = "10101" and C4 = "11010" and C5 = BC report "values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
