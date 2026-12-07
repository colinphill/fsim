-- SPDX-License-Identifier: Apache-2.0
--
-- Programs that reach themselves through other programs (IEEE 1076-2008
-- 4.2.1: ping and pong, even and odd), a record formal taking its element
-- constraints from the actual (4.2.2.2), and a protected method allocating
-- in an access type of its protected body (5.4, 5.6.2).
use std.textio.all;

package rec_pkg is
  procedure ping(n : integer; variable acc : inout integer);
  procedure pong(n : integer; variable acc : inout integer);
  function even(n : natural) return boolean;
  function odd(n : natural) return boolean;
  type rec_t is record
    a : bit_vector;
    b : integer_vector;
  end record;
  function sum_fields(r : rec_t) return integer;
  type counter_t is protected
    procedure add(values : integer_vector);
    impure function total return integer;
  end protected counter_t;
end package rec_pkg;

package body rec_pkg is
  procedure ping(n : integer; variable acc : inout integer) is
    variable l : line;
  begin
    write(l, string'("ping "));
    write(l, n);
    acc := (acc * 3 + l'length) mod 100003;
    deallocate(l);
    if n > 0 then
      pong(n - 1, acc);
    end if;
  end procedure;

  procedure pong(n : integer; variable acc : inout integer) is
  begin
    acc := (acc + 7 * n) mod 100003;
    if n > 0 then
      ping(n - 1, acc);
    end if;
  end procedure;

  function even(n : natural) return boolean is
  begin
    if n = 0 then
      return true;
    end if;
    return odd(n - 1);
  end function;

  function odd(n : natural) return boolean is
  begin
    if n = 0 then
      return false;
    end if;
    return even(n - 1);
  end function;

  function sum_fields(r : rec_t) return integer is
    variable s : integer := 0;
  begin
    for i in r.a'range loop
      if r.a(i) = '1' then
        s := s + i + 1;
      end if;
    end loop;
    for i in r.b'range loop
      s := s + r.b(i) * (i + 2);
    end loop;
    return s;
  end function;

  type counter_t is protected body
    type int_ptr is access integer_vector;
    variable total_v : integer := 0;

    procedure add(values : integer_vector) is
      variable p : int_ptr;
    begin
      p := new integer_vector'(values);
      for i in p'range loop
        total_v := total_v + p(i) * (i + 1);
      end loop;
      deallocate(p);
    end procedure;

    impure function total return integer is
    begin
      return total_v;
    end function;
  end protected body counter_t;
end package body rec_pkg;

use work.rec_pkg.all;

entity top is
end entity top;

architecture a of top is
  shared variable c : counter_t;
begin
  p1 : process
    variable acc : integer := 1;
    variable r1 : rec_t(a(3 downto 0), b(0 to 2));
  begin
    ping(5, acc);
    r1 := (a => "1010", b => (4, 5, 6));
    c.add((1, 2, 3));
    report "ctx p=" & integer'image(acc);
    report "ctx e=" & integer'image(boolean'pos(even(7)));
    report "ctx s=" & integer'image(sum_fields(r1));
    wait for 2 ns;
    report "ctx t=" & integer'image(c.total);
    wait;
  end process;

  p2 : process
    variable acc : integer := 2;
    variable r2 : rec_t(a(3 downto 0), b(0 to 2));
  begin
    wait for 1 ns;
    pong(4, acc);
    r2 := (a => "0110", b => (1, 1, 1));
    c.add((10, 20));
    report "ctx q=" & integer'image(acc);
    report "ctx o=" & integer'image(boolean'pos(odd(7)));
    report "ctx s2=" & integer'image(sum_fields(r2));
    wait;
  end process;
end architecture a;
