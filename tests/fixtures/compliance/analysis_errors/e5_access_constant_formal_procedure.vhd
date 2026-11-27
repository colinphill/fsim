-- fsim-expect: FSIM-ELAB-VHACCESS-030 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.1, 6.5.2: a formal parameter of mode in with no class
-- is an interface constant, and an interface constant shall not be of an
-- access type (the same rule in 1076-1987 4.3.3, 1993 4.3.2, 2019 6.5.2).
-- Vivado xsim 2025.2.1 rejects it at analysis (xvhdl VRFC 10-3337: formal
-- constant 'y' cannot be of a file type or access type).
entity e5_access_constant_formal_procedure is
end entity;

architecture test of e5_access_constant_formal_procedure is
  type uap is access bit_vector;
  procedure p(y : uap) is
  begin
  end procedure;
begin
end architecture;
