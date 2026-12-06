-- fsim: top=bf_uvvm_reduction_of_runtime_length_vector(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.2, 16.7: the unary logical operators (reductions) of a
-- vector whose length is known only when the subprogram runs: a variable
-- sized by a record element of a constant formal whose actual is a variable
-- (the UVVM uart_bfm_pkg shape: `variable v : std_logic_vector(
-- config.num_data_bits - 1 downto 0)` and `odd_parity` returning
-- `xnor(data)`), in operator and function-call form, and of an
-- unconstrained formal with such an actual. Null vectors give the
-- operator's identity (a NUM_DATA_BITS of 0 makes V and B null); STD_ULOGIC
-- metavalues follow the 1164 tables.
-- nvc 1.23.1 PASS. Vivado xsim 2025.2.1 differs only on `and` of a null
-- BIT_VECTOR ('0'; 9.2.2 gives '1'), otherwise PASS.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_reduction_of_runtime_length_vector is
end entity;

architecture t of bf_uvvm_reduction_of_runtime_length_vector is
  type t_cfg is record
    num_data_bits : natural range 0 to 8;
    parity_odd : boolean;
  end record;

  function odd_parity(constant data : std_logic_vector) return std_logic is
  begin
    return xnor(data);
  end function;

  function all_set(constant data : bit_vector) return bit is
  begin
    return and data;
  end function;

  procedure reduce(constant data : in std_logic_vector; constant config : in t_cfg;
                   variable r_and, r_or, r_xor, r_nand, r_nor, r_xnor, r_call, r_parity : out std_logic;
                   variable r_bit : out bit) is
    variable v : std_logic_vector(config.num_data_bits - 1 downto 0);
    variable b : bit_vector(0 to config.num_data_bits - 1);
  begin
    if data'length = config.num_data_bits then
      v := data;
      b := to_bitvector(data);
    end if;
    r_and := and v;
    r_or := or v;
    r_xor := xor v;
    r_nand := nand v;
    r_nor := nor v;
    r_xnor := xnor v;
    r_call := or(v);
    r_parity := odd_parity(v);
    r_bit := all_set(b);
  end procedure;
begin
  process
    variable cfg : t_cfg := (8, true);
    variable a, o, x, na, no, xn, c, p : std_logic;
    variable bt : bit;
  begin
    reduce(x"47", cfg, a, o, x, na, no, xn, c, p, bt);
    assert a = '0' and o = '1' and x = '0' report "FAIL x47 and/or/xor" severity failure;
    assert na = '1' and no = '0' and xn = '1' report "FAIL x47 nand/nor/xnor" severity failure;
    assert c = '1' and p = '1' and bt = '0' report "FAIL x47 call forms" severity failure;

    cfg := (5, true);
    reduce("11111", cfg, a, o, x, na, no, xn, c, p, bt);
    assert a = '1' and o = '1' and x = '1' report "FAIL ones and/or/xor" severity failure;
    assert na = '0' and no = '0' and xn = '0' and p = '0' and bt = '1' report "FAIL ones others" severity failure;

    reduce("1H1L1", cfg, a, o, x, na, no, xn, c, p, bt);
    assert a = '0' and o = '1' and x = '0' report "FAIL weak values" severity failure;

    reduce("1X111", cfg, a, o, x, na, no, xn, c, p, bt);
    assert a = 'X' and o = '1' and x = 'X' and xn = 'X' report "FAIL metavalue" severity failure;

    reduce("0U000", cfg, a, o, x, na, no, xn, c, p, bt);
    assert a = '0' and o = 'U' and x = 'U' report "FAIL uninitialized" severity failure;

    cfg := (0, true);
    reduce(x"47", cfg, a, o, x, na, no, xn, c, p, bt);
    assert a = '1' and o = '0' and x = '0' report "FAIL null and/or/xor" severity failure;
    assert na = '0' and no = '1' and xn = '1' and bt = '1' report "FAIL null others" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
