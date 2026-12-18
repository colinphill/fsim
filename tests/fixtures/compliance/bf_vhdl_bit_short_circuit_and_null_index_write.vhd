-- fsim: top=bf_vhdl_bit_short_circuit_and_null_index_write(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- AND, OR, NAND and NOR of BIT are short-circuit operations (IEEE
-- 1076-2008 9.2.2). An indexed assignment to an element of a formal whose
-- actual is a null array fails only when it executes (8.4, 14.7.4): a
-- design whose call never reaches it runs.
entity bf_vhdl_bit_short_circuit_and_null_index_write is end;
architecture sim of bf_vhdl_bit_short_circuit_and_null_index_write is
  type iarr is array (integer range <>) of integer;
  procedure write_first(w : inout iarr; vn : in integer) is
    alias aw : iarr(vn to vn + w'length - 1) is w;
  begin
    if w'length > 0 then
      aw(vn) := 5;
      w(w'left + 1) := 6;
    end if;
  end;
begin
  process
    variable calls : natural := 0;
    impure function counted(b : bit) return bit is
    begin
      calls := calls + 1;
      return b;
    end function;
    variable zero : bit := '0';
    variable one : bit := '1';
    variable r : bit;
    variable u : iarr(0 to 3) := (10, 11, 12, 13);
    variable z : iarr(1 to 0);
  begin
    r := zero and counted('1');
    assert r = '0' and calls = 0 report "0 and" severity failure;
    r := one or counted('0');
    assert r = '1' and calls = 0 report "1 or" severity failure;
    r := zero nand counted('1');
    assert r = '1' and calls = 0 report "0 nand" severity failure;
    r := one nor counted('0');
    assert r = '0' and calls = 0 report "1 nor" severity failure;
    r := one and counted('1');
    assert r = '1' and calls = 1 report "1 and" severity failure;
    r := zero nor counted('0');
    assert r = '1' and calls = 2 report "0 nor" severity failure;
    r := zero xor counted('1');
    assert r = '1' and calls = 3 report "xor" severity failure;
    write_first(u, 2);
    write_first(z, 7);
    assert u = (5, 6, 12, 13) report "write_first" severity failure;
    report "PASS";
    wait;
  end process;
end;
