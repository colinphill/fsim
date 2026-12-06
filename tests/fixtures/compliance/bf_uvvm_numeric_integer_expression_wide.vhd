-- fsim: top=bf_uvvm_numeric_integer_expression_wide(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.8.5.3: the NUMERIC_STD operators of a vector and an
-- INTEGER or NATURAL convert the integer's value to the operation's length
-- (TO_UNSIGNED, TO_SIGNED). Here the integer is an expression (a sum, a
-- negation) and the operation is wider than 64 bits. UVVM func_cov_pkg
-- create_bin_range: `v_div_range * (i + 1) - 1` with a 33-bit v_div_range,
-- a 66-bit product.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_uvvm_numeric_integer_expression_wide is
end entity;

architecture test of bf_uvvm_numeric_integer_expression_wide is
begin
  process
    variable k : natural := 1;
    variable n : integer := -3;
    variable v : unsigned(32 downto 0) := to_unsigned(63, 33);
    variable s : signed(65 downto 0) := to_signed(10, 66);
    variable r : integer;
  begin
    assert v * (k + 1) = to_unsigned(126, 66) report "FAIL product of a sum" severity failure;
    assert v * (k + 1) - 1 = to_unsigned(125, 66) report "FAIL product minus one" severity failure;
    assert s + (-2) = to_signed(8, 66) report "FAIL plus a negation" severity failure;
    assert s - (n * 2) = to_signed(16, 66) report "FAIL minus a product" severity failure;
    assert s * (n + 1) = to_signed(-20, 132) report "FAIL signed product of a sum" severity failure;
    for i in 0 to 3 loop
      r := to_integer(resize(to_signed(2, 34) + signed(resize(v * (i + 1) - 1, 34)), 32));
      assert r = 2 + 63 * (i + 1) - 1 report "FAIL bin bound " & integer'image(i) severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;
