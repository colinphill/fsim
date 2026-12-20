-- fsim-expect: FSIM-ELAB-VHACCESS-030 std=2019 lines=7-23
-- fsim-expect: FSIM-ELAB-VHBODY-001 std=2019 lines=26-41
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 2 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== e5_access_constant_formal_impure_2019 ====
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

-- ==== e5_architecture_generic_subprogram_without_body ====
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
