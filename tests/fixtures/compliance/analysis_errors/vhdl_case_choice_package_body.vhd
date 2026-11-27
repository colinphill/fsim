-- fsim-expect: FSIM-ELAB-VHDLCASE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.9, 9.4.2: a case choice is locally static, in a
-- subprogram of a package body as anywhere; KU + 2, KU a formal parameter,
-- is not.
package vhdl_case_choice_package_body is
  function f(ku : integer; x : integer) return integer;
end package;

package body vhdl_case_choice_package_body is
  function f(ku : integer; x : integer) return integer is
  begin
    case x is
      when ku + 2 => return 1;
      when others => return 2;
    end case;
  end function;
end package body;
