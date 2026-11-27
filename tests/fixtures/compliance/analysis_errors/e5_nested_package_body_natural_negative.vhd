-- fsim-expect: FSIM-ELAB-VHRANGE-003 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2, 5.2.1: an initial value belongs to the subtype of
-- the variable; NATURAL excludes -1, in a nested package body as anywhere.
-- Vivado xsim 2025.2.1 rejects it too (xelab VRFC 10-1537).
package e5_nested_package_body_natural_negative is
  procedure run_outer;
end package;

package body e5_nested_package_body_natural_negative is
  package inner is
    procedure run;
  end package inner;

  package body inner is
    procedure run is
      variable n : natural := -1;
    begin
      null;
    end procedure;
  end package body inner;

  procedure run_outer is
  begin
    inner.run;
  end procedure;
end package body;

entity e5_nested_package_body_natural_negative_tb is
end entity;

architecture a of e5_nested_package_body_natural_negative_tb is
begin
  process
  begin
    work.e5_nested_package_body_natural_negative.run_outer;
    wait;
  end process;
end architecture;
