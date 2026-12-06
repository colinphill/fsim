-- fsim: top=bf_uvvm_unsigned_signal_formal_length(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A signal formal of an unconstrained array type takes the index range of
-- its actual (IEEE 1076-2008 4.2.2.3, 6.5.6.3); 'LENGTH, 'LEFT and 'RANGE of
-- the formal read that range (16.2.3). NUMERIC_STD UNSIGNED / SIGNED signals
-- (16.8.1) as well as STD_LOGIC_VECTOR. UVVM sbi_bfm_pkg sbi_write:
-- signal addr : inout unsigned; ... addr'length.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_uvvm_unsigned_signal_formal_length is
end entity;
architecture t of bf_uvvm_unsigned_signal_formal_length is
  signal a  : unsigned(7 downto 0) := x"5A";
  signal b  : unsigned(2 to 9);
  signal s  : signed(3 downto 0);
  signal sv : std_logic_vector(11 downto 4);
  procedure chk_u(signal addr : in unsigned; constant l : natural;
                  constant lf : integer; constant tag : string) is
    constant C_L : natural := addr'length;
    variable v   : unsigned(addr'length - 1 downto 0);
  begin
    assert C_L = l report "FAIL " & tag & " length" severity failure;
    assert addr'left = lf report "FAIL " & tag & " left" severity failure;
    assert v'length = l report "FAIL " & tag & " v" severity failure;
  end procedure;
  procedure chk_s(signal x : in signed; constant l : natural) is
  begin
    assert x'length = l report "FAIL signed length" severity failure;
  end procedure;
  procedure chk_v(signal x : in std_logic_vector; constant l : natural) is
  begin
    assert x'length = l and x'left = 11 report "FAIL slv" severity failure;
  end procedure;
begin
  process
  begin
    chk_u(a, 8, 7, "a");
    chk_u(b, 8, 2, "b");
    chk_s(s, 4);
    chk_v(sv, 8);
    report "PASS";
    wait;
  end process;
end architecture;
