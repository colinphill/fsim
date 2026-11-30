-- fsim: top=m45_aggregate_string_slice_named_array(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.2, 9.3.3.3: in an aggregate of an array type whose
-- elements are scalars, the value of a range choice that is a string
-- literal is a slice of the aggregate's type (a string literal is never a
-- scalar value), whatever the array type is named: a constrained array
-- type of BIT, an unconstrained one of STD_ULOGIC, an enumeration of
-- character literals. F-K-V151. Vivado xsim 2025.2.1 passes every check.
library ieee;
use ieee.std_logic_1164.all;

entity m45_aggregate_string_slice_named_array is
end entity m45_aggregate_string_slice_named_array;

architecture t of m45_aggregate_string_slice_named_array is
  type bv8 is array (7 downto 0) of bit;
  type ul_vec is array (natural range <>) of std_ulogic;
  type tri is ('0', '1', 'Z');
  type tri_vec is array (0 to 5) of tri;
  constant c1 : bv8 := (7 downto 4 => "1100", others => '1');
  constant c2 : bv8 := (7 downto 4 => "1100", 3 downto 0 => "0101");
  constant c3 : ul_vec(3 downto 0) := (3 downto 2 => "ZX", 1 downto 0 => "01");
  constant c4 : tri_vec := (0 to 2 => "Z10", others => 'Z');
  signal s : bv8;
begin
  process
    variable v : bv8;
  begin
    v := (7 downto 6 => "01", 5 downto 0 => "110011");
    s <= (7 downto 2 => "101010", 1 downto 0 => "11");
    wait for 1 ns;
    assert c1 = "11001111" report "FAIL: c1" severity failure;
    assert c2 = "11000101" report "FAIL: c2" severity failure;
    assert c3 = "ZX01" report "FAIL: c3" severity failure;
    assert c4 = ('Z', '1', '0', 'Z', 'Z', 'Z') report "FAIL: c4" severity failure;
    assert v = "01110011" report "FAIL: v" severity failure;
    assert s = "10101011" report "FAIL: s" severity failure;
    report "PASS";
    wait;
  end process;
end architecture t;
