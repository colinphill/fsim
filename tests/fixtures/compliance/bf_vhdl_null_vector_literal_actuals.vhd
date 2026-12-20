-- fsim: top=bf_vhdl_null_vector_literal_actuals(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.1, 9.3.2, 15.8: a null string or bit string literal is
-- a legal actual of an unconstrained formal: the formal is a null array. Its
-- 'LENGTH is 0, a loop over its range runs no iteration, and it equals every
-- other null array of its type (9.2.3).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_null_vector_literal_actuals is
end entity;

architecture a of bf_vhdl_null_vector_literal_actuals is
  function ones (v : bit_vector) return natural is
    variable n : natural := 0;
  begin
    for i in v'range loop
      if v(i) = '1' then
        n := n + 1;
      end if;
    end loop;
    return n;
  end function;

  function size (v : std_ulogic_vector) return natural is
  begin
    return v'length;
  end function;

  function same (x, y : std_ulogic_vector) return boolean is
  begin
    return x = y;
  end function;

  procedure measure (v : in bit_vector; n : out natural) is
  begin
    n := v'length + 10 * ones(v);
  end procedure;
begin
  process
    variable n : natural;
  begin
    assert ones(b"") = 0 report "null bit string" severity failure;
    assert ones("") = 0 report "null string" severity failure;
    assert ones(b"101") = 2 report "bit string" severity failure;
    assert size(b"") = 0 and size(x"") = 0 report "null length" severity failure;
    assert size("UX0") = 3 report "length" severity failure;
    assert same(b"", b"") report "null arrays" severity failure;
    assert not same(b"", b"0") report "null and one" severity failure;
    measure(b"", n);
    assert n = 0 report "null procedure actual" severity failure;
    measure(b"11", n);
    assert n = 22 report "procedure actual" severity failure;
    report "PASS" severity note;
    wait;
  end process;
end architecture;
