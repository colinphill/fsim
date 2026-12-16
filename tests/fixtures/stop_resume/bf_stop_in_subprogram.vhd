-- SPDX-License-Identifier: Apache-2.0
-- STOP inside nested subprograms (IEEE 1076-2008 16.5): the invoking
-- process pauses with them and, when the run continues, goes on after the
-- STOP with every value of the calls in progress; another process calls the
-- same subprograms meanwhile. A procedure that STOPs right after building
-- a TextIO LINE (its process's LINE heap) is called twice.
use std.env.all;
use std.textio.all;

package bf_stop_in_subprogram_pkg is
  type store is protected
    procedure add(v : integer);
    impure function total return integer;
  end protected;
  shared variable s : store;
  procedure inner(n : integer; acc : inout integer);
  procedure outer(n : integer; acc : inout integer);
  procedure note_and_stop(msg : string);
end package;

package body bf_stop_in_subprogram_pkg is
  type store is protected body
    variable sum : integer := 0;
    variable hist : integer_vector(0 to 3) := (others => 0);
    procedure add(v : integer) is
    begin
      sum := sum + v;
      hist(v mod 4) := hist(v mod 4) + 1;
    end procedure;
    impure function total return integer is
    begin
      return sum * 100 + hist(0) * 1000 + hist(1);
    end function;
  end protected body;

  procedure inner(n : integer; acc : inout integer) is
    variable local : integer := n * 3;
  begin
    s.add(n);
    if n = 5 then
      stop;
    end if;
    acc := acc + local;
  end procedure;

  procedure outer(n : integer; acc : inout integer) is
    variable before : integer := acc;
  begin
    inner(n, acc);
    inner(n + 1, acc);
    acc := acc + before;
  end procedure;

  procedure note_and_stop(msg : string) is
    variable text : line;
  begin
    write(text, string'("note "));
    write(text, msg);
    report text.all;
    deallocate(text);
    stop;
  end procedure;
end package body;

use work.bf_stop_in_subprogram_pkg.all;

entity bf_stop_in_subprogram is
end entity;

architecture sim of bf_stop_in_subprogram is
  signal tick : bit := '0';
begin
  tick <= not tick after 1 ns when now < 20 ns;

  first : process
    variable acc : integer := 0;
  begin
    for k in 1 to 6 loop
      wait on tick;
      outer(k, acc);
    end loop;
    report "first acc=" & integer'image(acc) & " total=" & integer'image(s.total);
    assert acc = 909 report "wrong acc" severity failure;
    assert s.total = 18405 report "wrong total" severity failure;
    note_and_stop("one");
    note_and_stop("two");
    report "PASS";
    wait;
  end process;

  second : process
    variable acc : integer := 0;
  begin
    for k in 10 to 13 loop
      wait on tick;
      outer(k, acc);
    end loop;
    report "second acc=" & integer'image(acc);
    wait;
  end process;
end architecture;
