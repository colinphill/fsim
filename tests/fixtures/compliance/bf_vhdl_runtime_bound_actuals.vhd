-- fsim: top=bf_vhdl_runtime_bound_actuals std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An unconstrained formal takes its index range from the actual (IEEE
-- 1076-2019 4.2.2.2), also when the actual is a conversion (9.3.6: the
-- operand's bounds), a slice by the range of another formal (8.5), the last
-- value of a signal formal (16.2.4), a formal of an enclosing subprogram of
-- a protected type, or a null qualified value (9.3.5).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_runtime_bound_actuals is
end entity;

architecture a of bf_vhdl_runtime_bound_actuals is
  type pos_vector is array (natural range <>) of positive;
  type rows is array (natural range <>) of std_logic_vector;

  impure function seeds(n : natural) return pos_vector is
    variable r : pos_vector(0 to 1);
  begin
    r(0) := n;
    r(1) := n + 1;
    return r;
  end function;

  function facts(v : std_logic_vector) return integer is
  begin
    return v'length * 100 + v'left * 10 + v'right;
  end function;

  function sum(value : integer_vector) return integer is
    variable s : integer := value'length * 100;
  begin
    for i in 0 to value'length - 1 loop
      s := s + value(value'low + i);
    end loop;
    return s;
  end function;

  function part(s : std_logic_vector(7 downto 0); a : std_logic_vector)
    return integer is
  begin
    return facts(s(a'range));
  end function;

  function name(v : std_logic_vector; tail : boolean := true) return string is
    alias bits : std_logic_vector(v'length - 1 downto 0) is v;
  begin
    if tail then
      return to_string(bits) & ".";
    end if;
    return to_hstring(bits);
  end function;

  procedure last(signal s : in unsigned; constant expected : in string) is
    constant got : string
      := name(std_logic_vector(s'last_value)) & name(std_logic_vector(s), false);
  begin
    assert got = expected report got & " last" severity failure;
  end procedure;

  -- The rows of the formal are those of the actual; the alias's are its own.
  function first_row(constant t : in rows) return std_logic_vector is
    alias fixed : rows(0 to t'length - 1)(3 downto 0) is t;
  begin
    return fixed(0);
  end function;

  signal u8 : unsigned(7 downto 0) := x"3c";
begin
  process
    variable s : std_logic_vector(7 downto 0) := x"b7";
    variable n : natural := 3;
    variable pv : pos_vector(0 to 1);
    variable iv : integer_vector(0 to 1);
    variable one : integer_vector(3 to 3) := (others => 77);
    constant table : rows(0 to 1)(3 downto 0) := ("1010", "0101");
  begin
    assert sum(integer_vector(seeds(4))) = 209
      report integer'image(sum(integer_vector(seeds(4)))) severity failure;
    -- The elements, not the index range, bound a converted value (9.3.6).
    pv := pos_vector(integer_vector(seeds(40)));
    iv := integer_vector(pv);
    one := integer_vector(pos_vector(one));
    assert iv = (40, 41) and one(3) = 77 severity failure;
    assert part(s, s(n downto 1)) = 331 and part(s, s(6 downto 5)) = 265
      report integer'image(part(s, s(n downto 1))) severity failure;
    assert first_row(table) = "1010"
      report to_string(first_row(table)) severity failure;
    assert name(std_logic_vector'("")) = "." report "null" severity failure;
    last(u8, "00111100.3C");
    wait for 1 ns;
    u8 <= x"a5";
    wait for 1 ns;
    last(u8, "00111100.A5");
    report "PASS";
    wait;
  end process;
end architecture;
