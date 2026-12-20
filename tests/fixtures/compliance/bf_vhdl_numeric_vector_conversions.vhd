-- fsim: top=bf_vhdl_numeric_vector_conversions std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Array types whose element types are closely related are closely related (IEEE 1076-2008 9.3.6):
-- every numeric type is related to every other, so a conversion converts each element, between
-- REAL and INTEGER elements also, and checks it against the target's element subtype.
entity bf_vhdl_numeric_vector_conversions is
end entity;
architecture test of bf_vhdl_numeric_vector_conversions is
  type integer_table is array (natural range <>) of integer;
  type real_table is array (natural range <>) of real;
  type count_table is array (positive range <>) of natural;
  signal last : real_vector(1 to 2) := (0.0, 0.0);

  function total(v : real_vector) return real is
    variable result : real := 0.0;
  begin
    for i in v'range loop
      result := result + v(i);
    end loop;
    return result;
  end function;
  function total(v : count_table) return integer is
    variable result : integer := 0;
  begin
    for i in v'range loop
      result := result + v(i) * i;
    end loop;
    return result;
  end function;
begin
  process
    variable whole : integer_vector(0 to 2) := (3, 4, 5);
    variable exact : real_vector(0 to 2) := (1.4, 2.6, 9.9);
    variable table : integer_table(2 downto 0) := (7, 8, 9);
    variable values : real_table(1 to 3);
    variable counts : count_table(1 to 3);
    variable numbered : real_vector(1 to 3) := (1.4, 2.6, 9.9);
  begin
    exact := real_vector(whole);
    assert exact = (3.0, 4.0, 5.0) report "real_vector of integers" severity failure;
    exact := (1.4, 2.6, 9.9);
    whole := integer_vector(exact);
    assert whole = (1, 3, 10) report "integer_vector of reals" severity failure;
    values := real_table(table);
    assert values = (7.0, 8.0, 9.0) report "real_table of integers" severity failure;
    table := integer_table(values);
    assert table(2) = 7 and table(0) = 9 report "integer_table of reals" severity failure;
    counts := count_table(numbered);
    assert counts = (1, 3, 10) report "count_table of reals" severity failure;
    assert total(real_vector(whole)) = 14.0 report "actual of type real_vector" severity failure;
    assert total(count_table(numbered)) = 1 + 6 + 30 report "actual of type count_table" severity failure;
    assert total(real_vector(integer_vector(exact))) = 14.0 report "nested" severity failure;
    last <= real_vector(whole(1 to 2));
    wait for 1 ns;
    assert last = (3.0, 10.0) report "a slice" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
