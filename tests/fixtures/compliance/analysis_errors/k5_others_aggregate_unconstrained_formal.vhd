-- fsim-expect: FSIM-VHDL-ASSOC-003 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.3.3.3: an array aggregate with an others choice is the
-- actual only of a formal of a fully constrained array subtype.
entity k5_others_aggregate_unconstrained_formal is
end entity;

architecture a of k5_others_aggregate_unconstrained_formal is
  function count(v : bit_vector) return natural is
  begin
    return v'length;
  end function;
begin
  process
    variable n : natural;
  begin
    n := count((others => '1'));
    wait;
  end process;
end architecture;
