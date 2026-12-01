-- fsim: top=be_vhdl_shape_bounds(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Index ranges of values whose context leaves them open (IEEE 1076-2008):
-- a named aggregate has its choices' bounds, STRING as BIT_VECTOR (9.3.3.3);
-- a concatenation of null arrays is its right operand (9.2.5); `T'(x)` of an
-- unconstrained array type T is x, with x's range (9.3.5), also as an
-- operand of "&"; `5 & 6` is an INTEGER_VECTOR of two elements (9.2.5); the
-- result of a function named by an expanded name has its own length (8.3).
package be_vhdl_shape_bounds_p is
  function f(n : natural) return bit_vector;
end package;
package body be_vhdl_shape_bounds_p is
  function f(n : natural) return bit_vector is
    variable r : bit_vector(1 to n);
  begin
    return r;
  end function;
end package body;

use work.be_vhdl_shape_bounds_p;
entity be_vhdl_shape_bounds is
end entity;
architecture a of be_vhdl_shape_bounds is
  type row_t is array (0 to 1) of integer;
  type matrix_t is array (natural range <>) of row_t;
  type iv is array (natural range <>) of integer;
  function size(v : integer_vector) return natural is
  begin
    return v'length;
  end function;
  function id(v : integer_vector) return integer_vector is
  begin
    return v;
  end function;
begin
  process
    constant c : string := (2 => 'b', 3 => 'c');
    constant b : bit_vector := (2 => '1', 3 => '0');
    variable x5 : bit_vector(5 to 6) := "10";
    variable y1 : bit_vector(1 to 2) := "01";
    constant n1 : bit_vector(3 to 2) := "";
    constant n2 : bit_vector(9 downto 10) := "";
    constant c1 : bit_vector := x5 & y1;
    constant c2 : bit_vector := n1 & n2;
    variable mx : matrix_t(0 to 0) := (0 => (1, 2));
    variable my : row_t := (3, 4);
    variable mz : matrix_t(0 to 1);
    variable ix : iv(0 to 1) := (5, 6);
    variable iz : iv(0 to 2);
    variable errors : natural := 0;
  begin
    if c'left /= 2 or c'right /= 3 or c(2) /= 'b' or c(3) /= 'c' then
      errors := errors + 1;
    end if;
    if b'left /= 2 or b'right /= 3 then
      errors := errors + 1;
    end if;
    if c1'left /= 0 or c1'right /= 3 then
      errors := errors + 1;
    end if;
    if c2'left /= 9 or c2'ascending or c2'length /= 0 then
      errors := errors + 1;
    end if;
    mz := matrix_t'(mx) & my;
    if mz(1)(1) /= 4 or mz(0)(0) /= 1 then
      errors := errors + 1;
    end if;
    iz := iv'(ix) & 7;
    if iz(0) /= 5 or iz(2) /= 7 then
      errors := errors + 1;
    end if;
    if size(5 & 6) /= 2 or id(5 & 6)(1) /= 6 then
      errors := errors + 1;
    end if;
    if be_vhdl_shape_bounds_p.f(3)'length /= 3 then
      errors := errors + 1;
    end if;
    if errors = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(errors);
    end if;
    wait;
  end process;
end architecture;
