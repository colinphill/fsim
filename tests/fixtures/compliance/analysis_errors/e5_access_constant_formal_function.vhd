-- fsim-expect: FSIM-ELAB-VHACCESS-030 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.1, 6.5.2: a formal parameter of a function with no
-- class is a constant, and an interface constant shall not be of an access
-- type. Vivado xsim 2025.2.1 rejects it at analysis (xvhdl VRFC 10-3337:
-- formal constant 'y' cannot be of a file type or access type).
entity e5_access_constant_formal_function is
end entity;

architecture test of e5_access_constant_formal_function is
  type uap is access bit_vector;
  function g(y : uap) return integer is
  begin
    return 0;
  end function;
begin
end architecture;
