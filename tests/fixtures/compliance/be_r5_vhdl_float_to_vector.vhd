-- fsim: top=be_r5_vhdl_float_to_vector(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.10, float_generic_pkg to_unsigned / to_signed (FLOAT,
-- size | size_res, round_style): float_to_unsigned of the body, for binary32
-- and binary64 (gate BE R5, next-gate-found entry 145: they were taken as
-- NUMERIC_STD's integer resize of the raw bits). Also a parameterless FLOAT
-- function written as a name (9.3.4: `pos_inffp`). Vivado xsim 2025.2.1
-- prints PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.float_pkg.all;
entity be_r5_vhdl_float_to_vector is end entity;
architecture a of be_r5_vhdl_float_to_vector is
begin
  process
    variable d : float64 := to_float(6.75, float64'high, -float64'low);
    variable f : float32 := to_float(6.5, 8, 23);
    variable big : float32 := to_float(1000.0, 8, 23);
    variable neg : float32 := to_float(-5.5, 8, 23);
    variable x : float32;
    variable u : unsigned(7 downto 0);
    variable s : signed(7 downto 0);
    variable u2 : unsigned(1 downto 0);
    variable d2 : float64;
    variable inf : float32;
  begin
    u := to_unsigned(d, u'length);
    assert u = "00000111" report "float64 to_unsigned" severity failure;
    s := to_signed(-d, s'length);
    assert s = "11111001" report "float64 to_signed" severity failure;
    d2 := to_float(u, d2);
    assert to_real(d2) = 7.0 report "to_float (unsigned)" severity failure;
    assert to_unsigned(f, 8) = "00000110" report "nearest even" severity failure;
    assert to_unsigned(f, 8, round_inf) = "00000111" report "round_inf" severity failure;
    assert to_unsigned(f, u) = "00000110" report "size_res" severity failure;
    assert to_signed(f, s) = "00000110" report "signed size_res" severity failure;
    assert to_unsigned(big, 8) = "11111111" report "unsigned overflow" severity failure;
    assert to_signed(big, 8) = "01111111" report "signed overflow" severity failure;
    assert to_signed(-big, 8) = "10000000" report "signed negative overflow" severity failure;
    assert to_unsigned(neg, 8) = "00000000" report "unsigned of negative" severity failure;
    assert to_signed(neg, 8) = "11111010" report "signed negative" severity failure;
    assert to_unsigned(pos_inffp, 8) = "11111111" report "+inf" severity failure;
    assert to_signed(neg_inffp, 8) = "10000000" report "-inf" severity failure;
    assert to_string(to_unsigned(nanfp, 8)) = "XXXXXXXX" report "nan" severity failure;
    assert to_string(to_unsigned(x, 8)) = "XXXXXXXX" report "metavalue" severity failure;
    u2 := to_unsigned(f, 2);
    assert u2 = "11" report "two elements" severity failure;
    assert to_unsigned(to_float(2.5, 8, 23), 8) = "00000010" report "tie to even" severity failure;
    inf := pos_inffp;
    assert classfp(inf) = pos_inf report "pos_inffp name" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
