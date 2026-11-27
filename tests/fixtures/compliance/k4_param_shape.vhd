-- fsim: top=k4_param_shape(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2 e), 14.6, 9.4.3, 4.2.2.2: an interface object whose
-- subtype is unconstrained takes its index range (and the element
-- constraints of a record's elements) from the actual (5.3.2.2 e) 3)), and
-- the subprogram body's declarative part, elaborated at the call (14.6),
-- sees that shape through 'range, 'length, 'left and an alias of the
-- formal. The shape is not static (9.4.3); it is the shape of this call.
-- A package spec and body declare the same profile; each call still has its
-- own shape. A record formal passes by copy or by reference (4.2.2.2).
package k4_param_shape_pkg is
  type rec is record
    f : bit_vector;
    g : integer;
  end record;
  function span(a : bit_vector) return integer;
  function lefts(r : rec) return integer;
  function lefts3(r : rec) return integer;
end package;

package body k4_param_shape_pkg is
  function span(a : bit_vector) return integer is
    subtype t is integer range a'range;
    variable v : bit_vector(a'range);
  begin
    return v'length * 100 + a'left * 10 + t'right;
  end function;

  function lefts(r : rec) return integer is
    subtype t is bit_vector(r.f'range);
    variable v : t;
  begin
    return v'length * 100 + r.f'left * 10 + r.g;
  end function;

  function lefts3(r : rec) return integer is
    subtype t is bit_vector(r.f'range);
    variable v : t;
  begin
    return v'length * 100 + r.f'left * 10 + r.g;
  end function;
end package body;

use work.k4_param_shape_pkg.all;

entity k4_param_shape is
end entity;

architecture a of k4_param_shape is

  function ranges(a : bit_vector) return integer is
    variable v : bit_vector(a'range) := a;
    variable w : bit_vector(1 to a'length) := a;
  begin
    -- v keeps a's range, w is re-indexed from 1
    return a'length * 1000 + v'left * 100 + w'left * 10 + w'right;
  end function;

  function aliased(a : bit_vector) return integer is
    alias b : bit_vector(a'range) is a;
    alias c : bit_vector(1 to a'length) is a;
    variable r : integer := 0;
  begin
    if b(a'left) = '1' then r := r + 1; end if;
    if c(1) = '1' then r := r + 10; end if;
    if c(a'length) = '1' then r := r + 100; end if;
    return r * 1000 + b'left * 10 + c'right;
  end function;

  signal s_down : bit_vector(7 downto 4) := "1010";
  signal s_up   : bit_vector(3 to 6) := "0101";
  constant k    : bit_vector(0 to 2) := "011";

  subtype rec4 is rec(f(1 to 4));
  subtype rec3 is rec(f(5 downto 3));
begin
  process
    variable r4 : rec4 := (f => "1010", g => 7);
  begin
    assert lefts(r4) = 417 severity failure;
    assert lefts(r4) = 4 * 100 + 1 * 10 + 7 severity failure;
    wait;
  end process;

  -- A second function with the same body for the second record subtype:
  -- Vivado xsim 2025.2.1 reuses the element shape of one call of lefts for
  -- another call with a different element constraint (found writing this
  -- fixture), so each function sees one record subtype.
  process
    variable r3 : rec3 := (f => "110", g => 2);
  begin
    assert lefts3(r3) = 3 * 100 + 5 * 10 + 2 severity failure;
    assert lefts3(r3) = 352 severity failure;
    wait;
  end process;

  process
  begin
    assert span(s_down) = 474 severity failure;
    assert span(s_up) = 436 severity failure;
    assert span(k) = 302 severity failure;
    assert span(s_down(6 downto 5)) = 265 severity failure;
    assert span(s_down) = 474 severity failure;

    assert ranges(s_down) = 4714 severity failure;
    assert ranges(s_up) = 4314 severity failure;
    assert ranges(k) = 3013 severity failure;
    assert ranges(s_down) = 4714 severity failure;

    -- s_down = "1010": b(7)='1', c(1)='1', c(4)='0'; b'left=7, c'right=4
    assert aliased(s_down) = 11 * 1000 + 70 + 4 severity failure;
    -- s_up = "0101": b(3)='0', c(1)='0', c(4)='1'; b'left=3, c'right=4
    assert aliased(s_up) = 100 * 1000 + 30 + 4 severity failure;
    assert aliased(k) = 100 * 1000 + 0 + 3 severity failure;

    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;
