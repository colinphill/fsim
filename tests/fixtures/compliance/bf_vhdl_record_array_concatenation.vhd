-- fsim: top=bf_vhdl_record_array_concatenation std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Chains of "&" over arrays of records as actuals of an unconstrained formal (IEEE 1076-2008 4.2.2.2, 9.2.5).
entity bf_vhdl_record_array_concatenation is end entity;
architecture sim of bf_vhdl_record_array_concatenation is
  type item is record
    value : integer;
    flags : bit_vector(1 to 3);
  end record;
  type items is array (natural range <>) of item;
  function one(n : integer) return items is
    variable result : items(0 to 0) := (others => (n, "101"));
  begin
    return result;
  end function;
  function many(count : natural) return items is
    variable result : items(1 to count);
  begin
    for i in result'range loop
      result(i) := (i, "011");
    end loop;
    return result;
  end function;
  function digits(a : items) return integer is
    variable result : integer := 0;
  begin
    for i in a'range loop
      result := result * 10 + a(i).value;
    end loop;
    return result;
  end function;
  procedure check(constant a : in items; length, value : in integer) is
  begin
    assert a'length = length and digits(a) = value severity failure;
    assert a(a'right).flags(3) = '1' severity failure;
  end procedure;
begin
  process
    variable v : items(0 to 1) := ((4, "001"), (5, "111"));
    variable n : natural := 2;
  begin
    n := n + 1;
    check(one(1) & one(2) & one(3), 3, 123);
    check(one(1) & (one(2) & one(3)), 3, 123);
    check(one(1) & v & one(9) & v, 6, 145945);
    check((v & v) & item'(3, "001"), 5, 45453);
    check(item'(7, "001") & v & v(0), 4, 7454);
    check(many(n) & one(8) & v, 6, 123845);
    check(one(8) & many(n) & many(n - 1), 6, 812312);
    report "PASS";
    wait;
  end process;
end architecture;
