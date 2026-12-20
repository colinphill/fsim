-- fsim: top=bf_vhdl_part_range_slices std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Slices of parts of variables by another object's range, or with run-time bounds and an aggregate
-- value (IEEE 1076-2008 8.5, 9.3.3.3, 10.6.2.1).
entity bf_vhdl_part_range_slices is end entity;
architecture sim of bf_vhdl_part_range_slices is
  type item is record
    flags : bit_vector(7 downto 0);
    data : integer_vector(0 to 3);
    name : string(1 to 4);
  end record;
  type items is array (natural range <>) of item;
  type rows is array (natural range <>) of integer_vector(0 to 3);
  type words is array (natural range <>) of bit_vector(7 downto 0);
  constant blank : item := (x"00", (others => 0), "....");
  function up(n : natural) return integer_vector is
    variable r : integer_vector(0 to n - 1);
  begin
    for i in r'range loop
      r(i) := i + 1;
    end loop;
    return r;
  end function;
  procedure run(n, k : natural; a : integer_vector; b : bit_vector) is
    variable r : item := blank;
    variable x : items(0 to 2) := (others => blank);
    variable y : items(0 to n + 1) := (others => blank);
    variable h : rows(0 to n) := (others => (4, 5, 6, 7));
    variable g : words(0 to n) := (others => x"00");
  begin
    r.data(a'range) := a;
    assert r.data = (7, 8, 0, 0) severity failure;
    x(k).data(a'range) := a;
    y(k).data(a'range) := a;
    h(k)(a'range) := a;
    assert x(k).data = (7, 8, 0, 0) and y(k).data = (7, 8, 0, 0) and h(k) = (7, 8, 6, 7) severity failure;
    x(k).flags(b'range) := b;
    y(k).flags(b'range) := b;
    g(k)(b'range) := b;
    assert x(k).flags = x"0c" and y(k).flags = x"0c" and g(k) = x"0c" severity failure;
    x(k).data(n to 2) := (others => 9);
    y(k).data(n to 2) := (others => 9);
    h(k)(n to 2) := (others => 9);
    assert x(k).data = (7, 9, 9, 0) and y(k).data = (7, 9, 9, 0) and h(k) = (7, 9, 9, 7) severity failure;
    y(k).flags(5 downto n) := (5 => '1', others => '0');
    assert y(k).flags = x"20" severity failure;
    -- A null slice takes a null value.
    y(k).data(3 to n) := (others => 5);
    y(k).data(a'range) := up(a'length);
    assert y(k).data = (1, 2, 9, 0) severity failure;
    y(k).data(a'range) := (others => 3);
    h(k)(a'range) := y(k).data(a'range);
    assert y(k).data = (3, 3, 9, 0) and h(k) = (3, 3, 9, 7) severity failure;
    -- Nothing else changed.
    assert x(0) = blank and x(2) = blank and y(0) = blank and y(2) = blank severity failure;
    assert h(0) = (4, 5, 6, 7) and g(0) = x"00" severity failure;
  end procedure;
  type nibbles is array (natural range <>) of bit_vector(3 downto 0);
  -- Rows of an array parameter into a slice with its bounds, and joined.
  procedure joined_rows(a : nibbles) is
    variable u : nibbles(0 to 3) := (others => x"0");
  begin
    u(0 to a'high) := a(0 to 1);
    assert u = (x"1", x"2", x"0", x"0") severity failure;
    u := a & a;
    assert u = (x"1", x"2", x"1", x"2") severity failure;
    u := (others => x"F");
    u(a'length to 2 * a'length - 1) := nibbles(a);
    assert u = (x"F", x"F", x"1", x"2") severity failure;
  end procedure;
begin
  process
    variable flags : bit_vector(3 downto 2) := "11";
  begin
    run(1, 1, (7, 8), flags);
    joined_rows((x"1", x"2"));
    report "PASS";
    wait;
  end process;
end architecture;
