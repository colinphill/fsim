-- fsim: top=bf_uvvm_null_vector_conversion_and_assignment(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.7, 10.6.2.1, 5.3.2.2: STD_LOGIC_1164's TO_BITVECTOR,
-- TO_STDLOGICVECTOR and TO_STDULOGICVECTOR of a null array are null arrays
-- (the package body's result has the argument's length), and a null value
-- assigned to a variable whose bounds are known only when the subprogram
-- runs is legal when that variable is null too. The UVVM uart_bfm_pkg shape
-- with a configured NUM_DATA_BITS of 0: `v : std_logic_vector(
-- config.num_data_bits - 1 downto 0)` assigned from the unconstrained
-- formal, and TO_BITVECTOR of that formal.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_null_vector_conversion_and_assignment is
end entity;

architecture t of bf_uvvm_null_vector_conversion_and_assignment is
  procedure convert(constant data : in std_logic_vector; constant bits : in natural;
                    variable lengths : out integer_vector(0 to 5); variable seen : out bit_vector(0 to 7)) is
    variable v : std_logic_vector(bits - 1 downto 0);
    variable b : bit_vector(0 to bits - 1);
    variable u : std_ulogic_vector(1 to bits);
  begin
    seen := (others => '0');
    v := data;
    b := to_bitvector(data);
    u := to_stdulogicvector(to_bitvector(v));
    lengths := (v'length, b'length, u'length, to_bitvector(data)'length,
                to_stdlogicvector(b)'length, to_stdulogicvector(b)'length);
    for i in b'range loop
      seen(i) := b(i);
    end loop;
  end procedure;
begin
  process
    variable lengths : integer_vector(0 to 5);
    variable seen : bit_vector(0 to 7);
    constant empty : std_logic_vector(3 downto 4) := (others => '0');
    variable nb : bit_vector(0 to -1);
    variable nl : std_logic_vector(1 to 0);
  begin
    convert("01HL", 4, lengths, seen);
    assert lengths = (4, 4, 4, 4, 4, 4) report "FAIL non-null lengths" severity failure;
    assert seen(0 to 3) = "0110" report "FAIL non-null values" severity failure;

    convert("", 0, lengths, seen);
    assert lengths = (0, 0, 0, 0, 0, 0) report "FAIL null lengths" severity failure;
    assert seen = x"00" report "FAIL null values" severity failure;

    convert(empty, 0, lengths, seen);
    assert lengths = (0, 0, 0, 0, 0, 0) report "FAIL null constant lengths" severity failure;

    nb := to_bitvector(std_logic_vector'(""));
    nl := to_stdlogicvector(nb);
    assert nb'length = 0 and nl'length = 0 report "FAIL static null" severity failure;
    assert to_bitvector(empty)'length = 0 and to_stdulogicvector(nb)'length = 0
      report "FAIL static null lengths" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
