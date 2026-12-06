-- fsim: top=bf_vhdl_logic_conversion_runtime_length(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.7: STD_LOGIC_1164's TO_BITVECTOR, TO_STDULOGICVECTOR,
-- TO_STDLOGICVECTOR, TO_X01, TO_X01Z and TO_UX01 of a vector whose length
-- is known only when the call runs. The result has the argument's length,
-- indexed LENGTH-1 downto 0 (TO_X01, TO_X01Z, TO_UX01: 1 to LENGTH, the
-- package body's RESULT), and each element is the body's conversion of
-- the argument's element at the same position. The arguments are variables
-- whose bounds come from a formal, and the result of a function whose
-- length comes from a signal, so no tool folds them. Confirmed on Vivado
-- xsim 2025.2.1; nvc 1.23.1 agrees except for TO_X01's result range (it
-- gives LENGTH-1 downto 0, not the 2008 body's 1 to LENGTH).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_logic_conversion_runtime_length is
end entity;

architecture t of bf_vhdl_logic_conversion_runtime_length is
  signal n : natural := 0;
  function pattern(x : natural) return std_logic_vector is
    variable r : std_logic_vector(1 to x) := (others => 'H');
  begin
    if x > 1 then
      r(2) := 'Z';
    end if;
    return r;
  end function;
  procedure check(constant bits : in natural) is
    variable v : std_logic_vector(bits - 1 downto 0) := (others => 'L');
    variable a : std_ulogic_vector(0 to bits - 1);
    variable b : bit_vector(1 to bits);
    variable u : std_ulogic_vector(bits downto 1);
  begin
    if bits >= 4 then
      v(3 downto 0) := "1HUZ";
    end if;
    b := to_bitvector(v);
    a := to_stdulogicvector(b);
    if bits = 4 then
      assert b(1 to 4) = "1100" report "FAIL to_bitvector " & to_string(b) severity failure;
      assert a(0 to 3) = "1100" report "FAIL to_stdulogicvector " & to_string(a) severity failure;
      b := to_bitvector(v, '1');
      assert b(1 to 4) = "1111" report "FAIL xmap " & to_string(b) severity failure;
      u := to_x01(v);
      assert u(4 downto 1) = "11XX" report "FAIL to_x01 " & to_string(u) severity failure;
      u := to_x01z(v);
      assert u(4 downto 1) = "11XZ" report "FAIL to_x01z " & to_string(u) severity failure;
      u := to_ux01(v);
      assert u(4 downto 1) = "11UX" report "FAIL to_ux01 " & to_string(u) severity failure;
    end if;
    u := to_stdulogicvector(to_bitvector(v));
    assert to_bitvector(v)'left = bits - 1 and to_bitvector(v)'right = 0
      report "FAIL to_bitvector range" severity failure;
    assert to_x01(v)'left = 1 and to_x01(v)'right = bits
      report "FAIL to_x01 range" severity failure;
    assert to_stdlogicvector(b)'length = bits and to_stdulogicvector(b)'length = bits
      report "FAIL lengths" severity failure;
  end procedure;
begin
  process
    variable b : bit_vector(0 to 3);
    variable x : std_ulogic_vector(1 to 4);
  begin
    n <= 4;
    wait for 1 ns;
    check(4);
    check(6);
    check(0);
    b := to_bitvector(pattern(n));
    assert b = "1011" report "FAIL call to_bitvector " & to_string(b) severity failure;
    x := to_x01z(pattern(n));
    assert x = "1Z11" report "FAIL call to_x01z " & to_string(x) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
