-- fsim-expect-run: top=bf_vhdl_null_slice_target_length std=2008
-- fsim-expect-text: does not match its target's length
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1: a value with elements does not match a null slice.
entity bf_vhdl_null_slice_target_length is
end entity;

architecture sim of bf_vhdl_null_slice_target_length is
  function plain(v : bit_vector) return bit_vector is
  begin
    return v;
  end function;
begin
  process
    variable v : bit_vector(4 downto 0);
    variable w : bit_vector(7 downto 0);
  begin
    v(-1 downto 0) := plain(w);
    report "VIOLATION MISSED";
    wait;
  end process;
end architecture;
