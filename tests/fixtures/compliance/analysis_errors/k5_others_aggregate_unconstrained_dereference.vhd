-- fsim-expect: FSIM-VHDL-SEM-132 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.3 e): an array aggregate with an others choice is the
-- value of an assignment only when the target is a declared object of a fully
-- constrained array subtype or a slice name. The object an access value
-- designates (`p.all`, 8.3) whose access type designates an unconstrained
-- array subtype has neither. nvc 1.23.1 and Vivado xsim 2025.2.1 reject it.
entity k5_others_aggregate_unconstrained_dereference is
end entity;

architecture a of k5_others_aggregate_unconstrained_dereference is
  type bits_ptr is access bit_vector;
begin
  process
    variable p : bits_ptr := new bit_vector(7 downto 0);
  begin
    p.all := (others => '1');
    wait;
  end process;
end architecture;
