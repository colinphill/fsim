-- fsim: top=k4_param_record_runtime_shape(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.3, 5.3.2.2 e) 3), 4.2.2.2, 6.4.2.3, 14.4.2.5, 14.6,
-- 10.6.2.1: a record formal whose element type is an unconstrained array
-- takes that element's index range from its actual, in every mode, whether
-- the actual's range is static or known only when the call runs; a record
-- object declared with a non-static element constraint
-- (`variable x : rec(f(n downto 1))`) has that range when its declaration
-- is elaborated. 'LENGTH, 'LEFT, 'RIGHT, 'RANGE and indexing of the element
-- see the range of this call or this elaboration; an out or inout formal is
-- copied back to its actual.
package k4_param_record_runtime_shape_pkg is
  type rec is record
    f : bit_vector;
    g : integer;
  end record;
  -- 1000 * length + 100 * left + 10 * right + ones in f + g
  function info(r : rec) return integer;
end package;

package body k4_param_record_runtime_shape_pkg is
  function info(r : rec) return integer is
    variable c : integer := 0;
  begin
    for i in r.f'range loop
      if r.f(i) = '1' then c := c + 1; end if;
    end loop;
    return r.f'length * 1000 + r.f'left * 100 + r.f'right * 10 + c + r.g;
  end function;
end package body;

use work.k4_param_record_runtime_shape_pkg.all;

entity k4_param_record_runtime_shape is
end entity;

architecture a of k4_param_record_runtime_shape is

  -- a constant-class formal
  function cinfo(constant r : rec) return integer is
  begin
    return r.f'length * 100 + r.f'left * 10 + r.f'right;
  end function;

  -- the formal's element range constrains a local subtype and a local
  -- record's element (14.6); y.f takes r.f's elements, keeping 1 to n
  function lefts(r : rec) return integer is
    subtype t is bit_vector(r.f'range);
    variable v : t;
    variable y : rec(f(1 to r.f'length));
    variable first : integer := 0;
  begin
    y.f := r.f;
    if y.f(1) = '1' then first := 1; end if;
    return v'length * 1000 + v'left * 100 + y.f'right * 10 + first;
  end function;

  -- inout: the leftmost element set, g increased by the length
  procedure bump(variable r : inout rec) is
  begin
    r.f(r.f'left) := '1';
    r.g := r.g + r.f'length;
  end procedure;

  -- out: every element b, g the length
  procedure fill(variable r : out rec; b : bit) is
  begin
    for i in r.f'range loop
      r.f(i) := b;
    end loop;
    r.g := r.f'length;
  end procedure;

  -- a record local of non-static element range n downto 1, passed to
  -- in and inout formals
  function mk(n : integer) return integer is
    variable x : rec(f(n downto 1));
  begin
    x.g := 1;
    bump(x);
    return info(x);
  end function;

  -- an out formal given a record local of non-static range
  function mkfill(n : integer) return integer is
    variable x : rec(f(1 to n));
  begin
    fill(x, '1');
    return info(x) * 10 + cinfo(x) mod 10;
  end function;

  -- a constant and a variable of non-static element range given aggregate
  -- values, whose (others => e) takes the element's own range (9.3.3.3),
  -- then a whole record assigned: x.f keeps n downto 1 and takes c.f's
  -- elements (10.6.2.1)
  function agg(n : integer) return integer is
    constant c : rec(f(1 to n)) := (f => (others => '1'), g => 5);
    variable x : rec(f(n downto 1)) := (f => (others => '0'), g => 0);
    variable before : integer;
  begin
    before := info(x);
    x := (f => (others => '1'), g => 1);
    assert info(x) = n * 1000 + n * 100 + 10 + n + 1 severity failure;
    x := c;
    return (info(x) * 10 + info(c) mod 10) * 10 + before mod 10;
  end function;

  subtype rec4 is rec(f(1 to 4));
  subtype rec3 is rec(f(5 downto 3));
  signal n : integer := 4;
begin
  process
    variable r4 : rec4 := (f => "1010", g => 7);
    variable r3 : rec3 := (f => "110", g => 2);
    variable m : integer;
  begin
    wait for 1 ns;
    m := n;  -- 4, known only at run time

    -- in, static actuals
    assert info(r4) = 4 * 1000 + 1 * 100 + 4 * 10 + 2 + 7 severity failure;
    assert info(r3) = 3 * 1000 + 5 * 100 + 3 * 10 + 2 + 2 severity failure;
    -- in, an aggregate of static and of run-time element range
    assert info((f => (1 to 4 => '1'), g => 2)) = 4146 severity failure;
    assert info((f => (1 to m => '1'), g => 2)) = 4146 severity failure;
    -- (2 to m: a named aggregate's direction is its index subtype's,
    -- NATURAL's, 9.3.3.3)
    assert info((f => (2 to m => '1'), g => 0)) = 3000 + 200 + 40 + 3
      severity failure;
    -- constant class
    assert cinfo(r4) = 414 severity failure;
    assert cinfo(r3) = 353 severity failure;
    -- local subtypes from the formal's element range
    assert lefts(r4) = 4141 severity failure;
    assert lefts(r3) = 3531 severity failure;
    -- record locals of run-time and static element range
    -- (n downto 1, all '0'; bump sets f(n) and g = 1 + n)
    assert mk(m) = 4 * 1000 + 4 * 100 + 1 * 10 + 1 + 5 severity failure;
    assert mk(4) = 4416 severity failure;
    assert mk(3) = 3 * 1000 + 3 * 100 + 1 * 10 + 1 + 4 severity failure;
    assert mk(m - 1) = 3315 severity failure;
    -- (1 to n, all '1', g = n); cinfo's last digit is f'right = n
    assert mkfill(m) = (4000 + 100 + 40 + 4 + 4) * 10 + 4 severity failure;
    assert mkfill(2) = (2000 + 100 + 20 + 2 + 2) * 10 + 2 severity failure;
    -- record objects given aggregate and record values
    -- (x: 4 downto 1, all '1', g = 5; c: 1 to 4, all '1', g = 5;
    -- before: all '0', g = 0)
    assert agg(m) = ((4000 + 400 + 10 + 4 + 5) * 10 + 9) * 10 + 0
      severity failure;
    assert agg(2) = ((2000 + 200 + 10 + 2 + 5) * 10 + 7) * 10 + 0
      severity failure;
    -- inout and out with static actuals
    bump(r4);
    assert r4.g = 11 and r4.f = "1010" severity failure;
    bump(r3);
    assert r3.g = 5 and r3.f = "110" severity failure;
    fill(r4, '0');
    assert r4.g = 4 and r4.f = "0000" severity failure;
    fill(r3, '1');
    assert info(r3) = 3000 + 500 + 30 + 3 + 3 severity failure;

    report "PASS";
    wait;
  end process;
end architecture;
