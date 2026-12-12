-- SPDX-License-Identifier: Apache-2.0
-- Lowered-body cache fixture (REPLAN R8): package subprograms shared by
-- every call, one reading a package constant, one a package signal.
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
end package body;
