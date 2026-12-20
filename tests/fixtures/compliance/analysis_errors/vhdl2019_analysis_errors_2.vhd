-- fsim-expect: FSIM-FE-VHDECL-004 std=2019 lines=7-26
-- fsim-expect: FSIM-FE-VHDECL-004 std=2019 lines=29-43
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 2 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== e5_nested_package_generic_subprogram_without_body ====
-- IEEE 1076-2019 4.8, 4.10: an uninstantiated subprogram declared in a
-- package declaration (here one declared in an architecture, 4.7) has its
-- body in the package body; inner's body declares none for pick.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3724).
entity e5_nested_package_generic_subprogram_without_body is
end entity;

architecture test of e5_nested_package_generic_subprogram_without_body is
  package inner is
    function pick generic (type tt) parameter (x : tt) return tt;
    function one return integer;
  end package;
  package body inner is
    function one return integer is
    begin
      return 1;
    end function;
  end package body;
begin
end architecture;

-- ==== e5_package_generic_subprogram_without_body ====
-- IEEE 1076-2019 4.8, 4.10: an uninstantiated subprogram declared in a
-- package declaration has its body in the package body, as a subprogram
-- has; the package body declares none for pick.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3724).
package e5_package_generic_subprogram_without_body is
  function pick generic (type tt) parameter (x : tt) return tt;
  function one return integer;
end package;

package body e5_package_generic_subprogram_without_body is
  function one return integer is
  begin
    return 1;
  end function;
end package body;
