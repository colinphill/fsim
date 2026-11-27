-- fsim: top=vhdl_slice_element_index_20261126(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4, 8.5: an indexed name whose prefix is a slice of an
-- element of an array of arrays (`v3(1)(1 to 1)(1)`) denotes an element of
-- that element: the slice's index range is a subrange of the element's, so
-- the index selects within the element, as a target and as a value, with
-- constant and run-time indices. An element of a BIT_VECTOR element of a
-- record an access value designates (`q.a(i)`, 8.3) is one BIT.
-- Expected values verified on Vivado xsim 2025.2.1.
entity vhdl_slice_element_index_20261126 is
end entity;

architecture sim of vhdl_slice_element_index_20261126 is
  subtype idx is integer range 1 to 10;
  type aray1 is array (idx) of bit;
  type aray2 is array (idx range <>) of aray1;
  type rec is record
    a : bit_vector(3 downto 0);
    n : integer;
  end record;
  type prec is access rec;
begin
  p : process is
    variable v3 : aray2(1 to 2);
    variable v4 : aray2(1 to 2) := ("1000000000", "0010000000");
    variable v2 : aray1;
    variable q : prec := new rec'(a => "0000", n => 5);
    variable i : integer := 1;
    variable j : integer := 3;
  begin
    -- Targets (tc1119 of the VESTS suite, 6.5).
    v3(1)(1 to 1)(1) := '1';
    v3(1)(2 to 3)(3) := '1';
    v3(2)(i to j)(j) := '1';
    assert v3(1) = "1010000000" and v3(2) = "0010000000"
      report "slice element targets wrote " & to_string(v3(1)) & " "
        & to_string(v3(2))
      severity failure;
    -- Values.
    v2(1) := v4(1)(1 to 1)(1);
    v2(2) := v4(2)(2 to 3)(3);
    v2(3) := v4(i)(1 to 2)(i);
    v2(4) := v4(2)(i to j)(j);
    assert v2 = "1111000000"
      report "slice element values read " & to_string(v2)
      severity failure;
    -- An element of a STD.STANDARD vector element of a designated record.
    q.a(i) := '1';
    q.a(j) := '1';
    assert q.a = "1010" and q.n = 5
      report "q.a(i) wrote " & to_string(q.a)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
