-- fsim-expect: FSIM-ELAB-VHACCESS-030 std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.2.2.1, 6.5.2: an impure function may have formals of mode
-- inout or out (interface variables, which may be of an access type), but a
-- formal of mode in with no class is still an interface constant, which
-- shall not be of an access type. Vivado xsim 2025.2.1 rejects it at
-- analysis (xvhdl --2019 VRFC 10-3337: formal constant 'y' cannot be of a
-- file type or access type).
entity e5_access_constant_formal_impure_2019 is
end entity;

architecture test of e5_access_constant_formal_impure_2019 is
  type uap is access bit_vector;
  impure function g(y : uap) return integer is
  begin
    return 0;
  end function;
begin
end architecture;
