-- fsim: top=vhdl_static_call_array_ordering(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.3, 14.4.2.1: a pure function called with static array
-- actuals may be evaluated when the design is elaborated, and the value must
-- be the one the call computes when it runs. Its formals keep the array
-- values of their actuals: "01" < "10" is TRUE (lexicographic, '0' < '1' at
-- the leftmost element), whatever integer the bits would spell, and the body
-- with or without a report statement returns the same value.
entity vhdl_static_call_array_ordering is
end entity;

architecture a of vhdl_static_call_array_ordering is
  function blt(l, r : bit_vector) return boolean is
  begin
    return l < r;
  end function;
  function bge(l, r : bit_vector) return boolean is
  begin
    return l >= r;
  end function;
  function beq(l, r : bit_vector) return boolean is
  begin
    return l = r;
  end function;
  function ilt(l, r : integer_vector) return boolean is
  begin
    return l < r;
  end function;

  constant c_lt : boolean := blt("01", "10");
begin
  process
    variable x : bit_vector(1 to 2) := "01";
    variable y : bit_vector(1 to 2) := "10";
    variable b : boolean;
  begin
    b := blt("01", "10");
    assert b severity failure;
    assert blt("01", "10") severity failure;
    assert not blt("10", "01") severity failure;
    assert blt("011", "100") severity failure;
    assert not blt("100", "011") severity failure;
    assert blt(x, y) and not blt(y, x) severity failure;
    assert c_lt severity failure;
    assert bge("10", "01") and not bge("01", "10") severity failure;
    -- Different lengths are never equal, even when the bits spell the same
    -- number.
    assert not beq("01", "001") and beq("01", "01") severity failure;
    assert ilt((1, -2), (1, 0)) and not ilt((1, 0), (1, -2))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
