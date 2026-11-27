-- fsim: top=vhdl_mod_elaborated_constant_bound_20261127(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.7: A mod B has the sign of B (A = B*N + (A mod B),
-- |A mod B| < |B|), A rem B the sign of A. An index bound computed from an
-- element of a constant whose initializer calls an impure function
-- (elaborated, 14.4.2.1) folds with these rules: c(0) = -7, so
-- c(0) mod 3 = 2 and 0 to c(0) mod 3 has length 3; c(0) rem 3 = -1, so
-- 0 to c(0) rem 3 is a null range; 7 mod c(2) with c(2) = -3 is -2.
-- Verified on Vivado xsim 2025.2.1 (PASS).
entity vhdl_mod_elaborated_constant_bound_20261127 is
end entity;

architecture sim of vhdl_mod_elaborated_constant_bound_20261127 is
  type iv is array (0 to 2) of integer;
  impure function mk return iv is
  begin
    return (-7, 5, -3);
  end function;
  constant c : iv := mk;
  signal sm : bit_vector(0 to (c(0) mod 3));
  signal sr : bit_vector(0 to (c(0) rem 3));
begin
  check : process
    variable vm : bit_vector(0 to (c(0) mod 3));
    variable vn : bit_vector(1 to -(7 mod c(2)));
  begin
    assert sm'length = 3 and vm'length = 3
      report "FAIL: mod bound lengths " & integer'image(sm'length) & " "
        & integer'image(vm'length) severity failure;
    assert sr'length = 0
      report "FAIL: rem bound length " & integer'image(sr'length)
      severity failure;
    assert vn'length = 2
      report "FAIL: mod negative divisor length " & integer'image(vn'length)
      severity failure;
    assert c(0) mod 3 = 2 and c(0) rem 3 = -1 and 7 mod c(2) = -2
      report "FAIL: run-time mod/rem" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
