-- fsim-expect: FSIM-ELAB-VHBODY-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.1, 4.10: a subprogram declared in an architecture has
-- a body there whose profile conforms; Q(INTEGER) has none: the body of
-- Q(BIT), another overload (12.3), does not complete it.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3724).
entity e5_architecture_overload_without_body is
end entity;

architecture a of e5_architecture_overload_without_body is
  procedure q(x : integer);
  procedure q(x : bit) is
  begin
    null;
  end procedure;
begin
  process
  begin
    q('1');
    wait;
  end process;
end architecture;
