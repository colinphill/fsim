-- fsim: top=bf_vhdl_run_time_row_slices std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice of a row of an array of arrays, where the bounds of the rows are known only when the object is elaborated
-- (IEEE 1076-2008 5.3.2.2, 8.4, 8.5), is read and assigned, also by an aggregate whose others choice takes the slice's
-- index range (9.3.3.3) and through the range of another row (16.2.3).
entity bf_vhdl_run_time_row_slices is end entity;
architecture sim of bf_vhdl_run_time_row_slices is
  type rows is array (natural range <>) of integer_vector;
  procedure check(a, b : in integer_vector; e : in rows) is
    constant n : natural := a'length;
    variable v : rows(0 to 1)(0 to a'length + b'length - 1) := (others => (others => 7));
    variable d : rows(1 downto 0)(a'length + b'length downto 1) := (others => (others => 7));
    variable w : integer_vector(0 to 1);
    variable p : integer_vector(0 to a'length + b'length - 1) := (others => 0);
  begin
    v(1)(0 to 2) := (4, 5, 6);
    assert v(1) = (4, 5, 6, 7, 7) and v(0) = (7, 7, 7, 7, 7) severity failure;
    w := v(1)(1 to n);
    assert w = (5, 6) severity failure;
    v(0)(b'range) := b;
    assert v(0) = (3, 8, 9, 7, 7) severity failure;
    v(0)(n to n + 2) := v(1)(0 to n);
    assert v(0) = (3, 8, 4, 5, 6) severity failure;
    v(1)(1 to 3) := v(1)(0 to 2);
    assert v(1) = (4, 4, 5, 6, 7) severity failure;
    v(0)(0 to n) := (others => 3);
    assert v(0) = (3, 3, 3, 5, 6) severity failure;
    v(n - 2)(1 to n) := (1 => 8, others => 9);
    assert v(0) = (3, 8, 9, 5, 6) severity failure;
    v(1) := (others => n);
    assert v(1) = (2, 2, 2, 2, 2) severity failure;
    v(1) := a & b;
    assert v(1) = (1, 2, 3, 8, 9) severity failure;
    v(0)(0 to n - 3) := a(0 to n - 3);
    assert v(0) = (3, 8, 9, 5, 6) severity failure;
    d(1)(5 downto 4) := a;
    d(0)(n downto 1) := (others => 1);
    assert d(1) = (1, 2, 7, 7, 7) and d(0) = (7, 7, 7, 1, 1) severity failure;
    p(e(0)'range) := e(1);
    assert p = (4, 5, 6, 0, 0) severity failure;
    p(1 to n + 1) := e(n - 2)(e(1)'range);
    assert p = (4, 1, 2, 3, 0) severity failure;
    p(0 to n) := (others => 2);
    p(a'range) := (others => 5);
    assert p = (5, 5, 2, 3, 0) severity failure;
  end procedure;
begin
  process
  begin
    check((1, 2), (3, 8, 9), ((1, 2, 3), (4, 5, 6)));
    report "PASS";
    wait;
  end process;
end architecture;
