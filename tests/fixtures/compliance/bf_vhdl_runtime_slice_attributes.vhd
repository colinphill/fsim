-- fsim: top=bf_vhdl_runtime_slice_attributes std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Array attributes of slices of objects, and of rows of objects, whose bounds only run time gives
-- (IEEE 1076-2008 8.5, 16.2.3): the slice's range is its discrete range, a null slice has length 0.
entity bf_vhdl_runtime_slice_attributes is end entity;
architecture test of bf_vhdl_runtime_slice_attributes is
  type rows is array (natural range <>) of bit_vector;
  type switches is array (boolean range <>) of integer;

  procedure of_rows(a : rows; i : natural) is
  begin
    assert a(i)(a'element'left to a'element'left + 1)'length = 2 severity error;
    assert a(i)(a'element'left to a'element'left + 1)'left = a'element'left severity error;
    assert a(i)(a'element'range)'length = a'element'length severity error;
    assert a(i)(1 to 2)'length = 2 and a(i)(1 to 2)'right = 2 severity error;
    assert a(i)(i to i + 1)'length = 2 and a(i)(i to i + 1)'low = i severity error;
    assert a(i)(i + 1 to i)'length = 0 and a(i)(i + 1 to i)'left = i + 1 severity error;
    assert a(i)(i to i + 1)'ascending severity error;
  end procedure;

  procedure of_vector(a : bit_vector; n : natural) is
  begin
    assert a(a'left downto a'left - 1)'length = 2 severity error;
    assert a(a'left downto a'left - n)'right = a'left - n severity error;
    assert a(a'left downto a'left - n)'high = a'left severity error;
    assert a(a'range)'length = a'length severity error;
    assert a(a'range)'left = a'left severity error;
    assert not a(n + 1 downto n)'ascending severity error;
    assert a(n downto n + 1)'length = 0 severity error;
  end procedure;

  procedure of_switches(a : switches; last : boolean) is
  begin
    assert a(false to last)'length = boolean'pos(last) + 1 severity error;
    assert a(false to last)'right = last severity error;
    assert a(last to last)'left = last severity error;
  end procedure;
begin
  process is
    variable word : bit_vector(6 downto 2) := "10110";
  begin
    of_rows((bit_vector'("1010"), bit_vector'("0111")), 1);
    of_vector(word, 2);
    of_switches((4, 5), true);
    of_switches((4, 5), false);
    report "PASS";
    wait;
  end process;
end architecture;
