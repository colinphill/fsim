-- fsim-expect: FSIM-VHDL-SEM-132 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.3.3.3 e): an array aggregate with an others choice is the
-- value of an assignment only when the target's subtype is fully constrained
-- or the target is a slice name. The formal x is of the unconstrained
-- STD_LOGIC_VECTOR. nvc 1.23.1 rejects it at analysis; Vivado xsim 2025.2.1
-- accepts it.
library ieee;
use ieee.std_logic_1164.all;
entity bf_others_assignment_unconstrained_formal is
end entity;

architecture a of bf_others_assignment_unconstrained_formal is
  procedure p(signal x : out std_logic_vector) is
  begin
    x <= (others => '1');
  end procedure;
begin
end architecture;
