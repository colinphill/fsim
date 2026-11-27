-- fsim-expect: FSIM-ELAB-VHBODY-001 std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.2.1, 4.10: an uninstantiated subprogram declared in an
-- architecture has its body there, a generic subprogram body whose generic
-- list and specification conform; pick(x, y) has none: the body of pick(x),
-- another overload (12.3), does not complete it.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3724).
entity e5_architecture_generic_subprogram_without_body is
end entity;

architecture test of e5_architecture_generic_subprogram_without_body is
  function pick generic (type tt) parameter (x, y : tt) return tt;
  function pick generic (type tt) parameter (x : tt) return tt is
  begin
    return x;
  end function;
begin
end architecture;
