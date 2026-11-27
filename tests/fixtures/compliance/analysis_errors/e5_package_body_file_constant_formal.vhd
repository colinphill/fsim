-- fsim-expect: FSIM-ELAB-VHFILE-016 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.2: a formal parameter of a file type is of class file;
-- a constant formal of a file type in a package body subprogram is an error.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3337).
package e5_package_body_file_constant_formal is
  procedure run;
end package;

package body e5_package_body_file_constant_formal is
  type ft is file of integer;
  function f(c : ft) return integer is
  begin
    return 0;
  end function;
  procedure run is
  begin
    null;
  end procedure;
end package body;

entity e5_package_body_file_constant_formal_tb is
end entity;

architecture a of e5_package_body_file_constant_formal_tb is
begin
  process
  begin
    work.e5_package_body_file_constant_formal.run;
    wait;
  end process;
end architecture;
