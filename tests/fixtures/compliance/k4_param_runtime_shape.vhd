-- fsim: top=k4_param_runtime_shape(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2 e), 14.6, 9.4.3, 4.2.2.2, 6.6.2, 4.2.1, 8.4: the
-- index range of an unconstrained formal, and the value of a scalar formal,
-- are those of the call being elaborated (14.6), whether or not the actual
-- is static. Each subprogram is called with actuals whose shape or value is
-- known only when the call runs (a slice with a variable bound, a variable)
-- and with static ones; both must give the same answer. Covered: aliases
-- of the formal whose subtype indications give its own range or a new one
-- (6.6.2), a STRING formal's own bounds, an element of a result whose
-- bounds are those of the value returned (4.2.1, 8.4), the bounds of a
-- scalar subtype computed from a formal (16.2.2), and a nested subprogram
-- reading its parent's formals by up-level reference.
entity k4_param_runtime_shape is
end entity;

architecture a of k4_param_runtime_shape is

  -- ones in a, as 100s; b'right and b'left of an alias re-indexed from 1
  function ws(a : bit_vector) return integer is
    alias b : bit_vector(1 to a'length) is a;
    variable c : integer := 0;
  begin
    for i in b'range loop
      if b(i) = '1' then c := c + 1; end if;
    end loop;
    return c * 100 + b'right * 10 + b'left;
  end function;

  -- an alias keeping a's range, and one re-indexed downwards to 0
  function aliased(a : bit_vector) return integer is
    alias b : bit_vector(a'range) is a;
    alias c : bit_vector(a'length - 1 downto 0) is a;
    variable r : integer := 0;
  begin
    if b(a'left) = '1' then r := r + 1; end if;
    if c(0) = '1' then r := r + 10; end if;
    return r * 1000 + b'left * 10 + c'left;
  end function;

  -- a STRING formal has its actual's bounds, not 1 to its length
  function sl(s : string) return integer is
  begin
    return s'left * 100 + s'length * 10
      + character'pos(s(s'left)) - character'pos('0');
  end function;

  -- result twice as long as the argument, indexed from 1
  function dbl(a : bit_vector) return bit_vector is
    variable r : bit_vector(1 to 2 * a'length);
    variable j : integer := 1;
  begin
    for i in a'range loop
      r(j) := a(i);
      r(j + 1) := a(i);
      j := j + 2;
    end loop;
    return r;
  end function;

  -- scalar subtypes whose bounds come from the formal
  function th(n : integer) return integer is
    subtype t is integer range 0 to n - 1;
    subtype u is integer range n downto 2;
  begin
    return t'high * 100 + u'low * 10 + u'left;
  end function;

  -- a nested function reads its parent's formals and subtype
  function outer(n : integer; a : bit_vector) return integer is
    subtype t is integer range 0 to n - 1;
    function inner(k : integer) return integer is
      variable w : bit_vector(a'range);
    begin
      return k + w'left * 10 + a'length * 1000 + t'high * 10000;
    end function;
  begin
    return inner(n);
  end function;

  constant ones : bit_vector(1 to 10) := "1111011111";
  constant c8   : bit_vector(7 downto 0) := "10010110";
  constant str  : string(1 to 9) := "123456789";
  signal   s    : bit_vector(5 downto 3) := "101";
begin
  process
    variable k : integer := 3;
    variable m : integer := 5;
    variable j : integer := 4;
  begin
    -- ones(3 to 6) = "1101": 3 ones, b is 1 to 4
    assert ws(ones(k to 6)) = 341 report "ws run-time" severity failure;
    assert ws(ones(3 to 6)) = 341 report "ws static" severity failure;
    -- ones(4 to 9) = "101111": 5 ones, b is 1 to 6
    k := 4;
    assert ws(ones(k to 9)) = 561 report "ws run-time 2" severity failure;
    assert ws(ones(4 to 9)) = 561 report "ws static 2" severity failure;

    -- c8(6 downto 2) = "00101": b(6) = '0', c(0) = a(2) = '1', c'left 4
    k := 6;
    assert aliased(c8(k downto 2)) = 10064 report "aliased run-time"
      severity failure;
    assert aliased(c8(6 downto 2)) = 10064 report "aliased static"
      severity failure;

    -- str(3 to 5) = "345"
    k := 3;
    assert sl(str(k to 5)) = 333 report "sl run-time" severity failure;
    assert sl(str(3 to 5)) = 333 report "sl static" severity failure;

    -- c8(7 downto 5) = "100": dbl = "110000"
    assert dbl(c8(m + 2 downto 5))'length = 6 report "dbl length run-time"
      severity failure;
    assert dbl(c8(m + 2 downto 5))(1) = '1' report "dbl(1) run-time"
      severity failure;
    assert dbl(c8(m + 2 downto 5))(3) = '0' report "dbl(3) run-time"
      severity failure;
    assert dbl(c8(7 downto 5))(2) = '1' report "dbl(2) static"
      severity failure;
    assert dbl(c8(7 downto 5))(6) = '0' report "dbl(6) static"
      severity failure;

    -- t is 0 to 4, u is 5 downto 2
    assert th(m) = 425 report "th run-time" severity failure;
    assert th(5) = 425 report "th static" severity failure;

    -- a = s(4 downto 3): length 2, w'left 4; t'high 2; inner(3)
    assert outer(3, s(j downto 3)) = 22043 report "outer run-time"
      severity failure;
    assert outer(3, s(4 downto 3)) = 22043 report "outer static"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
