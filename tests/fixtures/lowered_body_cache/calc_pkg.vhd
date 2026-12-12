-- SPDX-License-Identifier: Apache-2.0
-- Lowered-body cache fixture (REPLAN R8): package subprograms shared by
-- every call, one reading a package constant, one a package signal.
use std.textio.all;
use work.dep_pkg.all;

package calc_pkg is
  constant K : integer := 3;
  signal ticks : integer := 7;
  function scale(x : integer) return integer;
  procedure accumulate(variable total : inout integer; x : in integer);
  function with_ticks(x : integer) return integer;
  -- A protected shared variable and a record constant: storage the
  -- design keeps by declaration and role.
  type counter_t is protected
    procedure add(n : integer);
    impure function get return integer;
  end protected;
  shared variable counter : counter_t;
  procedure bump(n : integer);
  type pair_t is record
    a : integer;
    b : integer;
  end record;
  constant PAIR : pair_t := (a => 2, b => 5);
  function pair_sum(x : integer) return integer;
  -- Storage a body makes at its first use: a protected object's heap and
  -- a package file's open flag and handle.
  type stack_t is protected
    procedure push(n : integer);
    impure function total return integer;
  end protected;
  shared variable stack : stack_t;
  procedure push_twice(n : integer);
  procedure log_value(n : integer);
  -- A subprogram's variable of protected type: an object of its own in
  -- the calling occurrence.
  procedure count_local(n : integer; result : out integer);
end package;

package body calc_pkg is
  function scale(x : integer) return integer is
  begin
    return x * K * M;
  end function;
  procedure accumulate(variable total : inout integer; x : in integer) is
  begin
    total := total + scale(x);
  end procedure;
  function with_ticks(x : integer) return integer is
  begin
    return x + ticks;
  end function;
  type counter_t is protected body
    variable count : integer := 0;
    procedure add(n : integer) is
    begin
      count := count + n;
    end procedure;
    impure function get return integer is
    begin
      return count;
    end function;
  end protected body;
  procedure bump(n : integer) is
  begin
    counter.add(n);
  end procedure;
  function pair_sum(x : integer) return integer is
  begin
    return x + PAIR.a + PAIR.b;
  end function;
  type stack_t is protected body
    type node_t;
    type node_ptr is access node_t;
    type node_t is record
      value : integer;
      next_node : node_ptr;
    end record;
    variable head : node_ptr := null;
    procedure push(n : integer) is
    begin
      head := new node_t'(n, head);
    end procedure;
    impure function total return integer is
      variable p : node_ptr := head;
      variable s : integer := 0;
    begin
      while p /= null loop
        s := s + p.value;
        p := p.next_node;
      end loop;
      return s;
    end function;
  end protected body;
  procedure push_twice(n : integer) is
  begin
    stack.push(n);
    stack.push(n + 1);
  end procedure;
  file log_file : text open write_mode is "cache_log.txt";
  procedure log_value(n : integer) is
    variable l : line;
  begin
    write(l, n);
    writeline(log_file, l);
  end procedure;
  procedure count_local(n : integer; result : out integer) is
    variable c : counter_t;
  begin
    c.add(n);
    c.add(n);
    result := c.get;
  end procedure;
end package body;
