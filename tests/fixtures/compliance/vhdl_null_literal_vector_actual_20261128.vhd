-- fsim: top=vhdl_null_literal_vector_actual_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.3.2, 9.3.3.3, 5.3.2.2, 16.2.3: a null string literal ""
-- associated with an unconstrained BIT_VECTOR or STRING formal is a
-- positional aggregate with no elements; the formal takes its null range
-- and 'LENGTH is 0. fsim used to reject the BIT_VECTOR form at run time
-- (FSIM-ELAB-VHARRAYATTR-001). Vivado xsim 2025.2.1 prints every length 0.
entity vhdl_null_literal_vector_actual_20261128 is
end entity;
architecture sim of vhdl_null_literal_vector_actual_20261128 is
  function len_bits (v : bit_vector) return natural is
  begin
    return v'length;
  end function;
  function len_text (v : string) return natural is
  begin
    return v'length;
  end function;
  constant c_bits : natural := len_bits("");
  constant c_text : natural := len_text("");
begin
  process
    variable v : natural;
  begin
    v := len_bits("");
    wait for 1 ns;
    report "v=" & integer'image(v) & " bits=" & integer'image(len_bits(""))
      & " text=" & integer'image(len_text("")) & " c_bits="
      & integer'image(c_bits) & " c_text=" & integer'image(c_text);
    assert v = 0 and len_bits("") = 0 and c_bits = 0
      report "FAIL: null BIT_VECTOR actual" severity failure;
    assert len_text("") = 0 and c_text = 0
      report "FAIL: null STRING actual" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
