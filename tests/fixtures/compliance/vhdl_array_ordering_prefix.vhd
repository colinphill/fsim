-- fsim: top=vhdl_array_ordering_prefix(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.3: the ordering of two discrete arrays is lexicographic
-- from the leftmost element, and when every element of the shorter operand
-- equals the matching element of the longer one, the shorter (a proper
-- prefix, whose tail is null) is the lesser; "<=" is "<" or "=", ">" is not
-- "<=" and ">=" is not "<". Arrays of different lengths are never equal, but
-- that decides only "=" and "/=", never an ordering. Checked on
-- INTEGER_VECTOR and BIT_VECTOR operands of different lengths, directly, as
-- variables and signals, and through a function whose formals are
-- unconstrained.
entity vhdl_array_ordering_prefix is
end entity;

architecture a of vhdl_array_ordering_prefix is
  function lt(l, r : integer_vector) return boolean is
  begin
    return l < r;
  end function;
  function le(l, r : integer_vector) return boolean is
  begin
    return l <= r;
  end function;
  function gt(l, r : integer_vector) return boolean is
  begin
    return l > r;
  end function;
  function ge(l, r : integer_vector) return boolean is
  begin
    return l >= r;
  end function;
  function bv_lt(l, r : bit_vector) return boolean is
  begin
    return l < r;
  end function;

  signal s3 : integer_vector(0 to 2) := (1, 2, 0);
  signal s2 : integer_vector(0 to 1) := (1, 2);
begin
  process
    variable v3 : integer_vector(0 to 2) := (1, 2, 0);
    variable v2 : integer_vector(0 to 1) := (1, 2);
    variable w3 : integer_vector(0 to 2) := (1, 1, 9);
    variable b3 : bit_vector(0 to 2) := "110";
    variable b2 : bit_vector(0 to 1) := "11";
  begin
    -- (1,2,0) against its proper prefix (1,2).
    assert not lt((1, 2, 0), (1, 2)) severity failure;
    assert not le((1, 2, 0), (1, 2)) severity failure;
    assert gt((1, 2, 0), (1, 2)) severity failure;
    assert ge((1, 2, 0), (1, 2)) severity failure;
    assert lt((1, 2), (1, 2, 0)) severity failure;
    assert le((1, 2), (1, 2, 0)) severity failure;
    assert not gt((1, 2), (1, 2, 0)) severity failure;
    assert not ge((1, 2), (1, 2, 0)) severity failure;
    -- A shorter operand that is no prefix: its leftmost difference decides.
    assert lt((1, 1, 9), (1, 2)) severity failure;
    assert not lt((1, 3), (1, 2, 0)) severity failure;
    -- Direct, on variables and on signals.
    assert not (integer_vector'(1, 2, 0) <= integer_vector'(1, 2))
      severity failure;
    assert not (v3 < v2) and not (v3 <= v2) and (v3 > v2) and (v3 >= v2)
      severity failure;
    assert (v2 < v3) and (v2 <= v3) and not (v2 > v3) and not (v2 >= v3)
      severity failure;
    assert (w3 < v2) and not (v2 < w3) severity failure;
    assert not (s3 < s2) and (s3 > s2) severity failure;
    assert not lt(v3, v2) and lt(v2, v3) severity failure;
    assert not lt(s3, s2) and lt(s2, s3) severity failure;
    assert v3 /= v2 and not (v3 = v2) severity failure;
    -- BIT_VECTOR: "110" > "11" > "10".
    assert not (b3 < b2) and (b2 < b3) and (b3 > b2) severity failure;
    assert not bv_lt("110", "11") and bv_lt("11", "110") severity failure;
    assert bv_lt("10", "110") severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
