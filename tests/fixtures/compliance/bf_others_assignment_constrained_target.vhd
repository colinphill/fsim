-- fsim: top=bf_others_assignment_constrained_target(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.3.3.3 e): an array aggregate with an others choice is the
-- value of an assignment whose target is of a fully constrained array subtype
-- (a formal declared constrained, a variable) or is a slice name, such as
-- x(x'range) of an unconstrained formal x.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
entity bf_others_assignment_constrained_target is
end entity;
architecture t of bf_others_assignment_constrained_target is
  signal s : std_logic_vector(3 downto 0);
  signal c : std_logic_vector(1 downto 0);
  procedure fill(signal x : out std_logic_vector; variable v : inout bit_vector) is
  begin
    x(x'range) <= (others => '1');
    v(v'range) := (others => '1');
  end procedure;
  procedure fill_c(signal x : out std_logic_vector(1 downto 0)) is
  begin
    x <= (others => '0');
  end procedure;
begin
  process
    variable w : bit_vector(0 to 2) := "000";
  begin
    fill(s, w);
    fill_c(c);
    wait for 1 ns;
    assert s = "1111" and w = "111" and c = "00" report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
