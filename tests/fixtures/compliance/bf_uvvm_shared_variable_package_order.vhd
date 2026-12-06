-- fsim: top=bf_uvvm_shared_variable_package_order(t) std=2008 compat=legacy-unprotected-shared-variable
-- SPDX-License-Identifier: Apache-2.0
-- A default parameter naming an unprotected shared variable of another
-- package (VHDL-1993 rule kept by --vhdl-compatibility
-- legacy-unprotected-shared-variable), read while a package signal's
-- initial value is evaluated (IEEE 1076-2008 14.4.2.5, 14.2): the other
-- package is elaborated first whatever the names' order (here the user's
-- sorts first). UVVM: shared_default_log_destination in adaptations_pkg read
-- by log()'s default while vvc_methods_pkg's VVCT signal is elaborated.
-- nvc 1.23.1 (-a --relaxed) and Vivado xsim 2025.2.1 pass.
package zz_bf_uvvm_svpo_config is
  shared variable shared_dest : integer := 7;
end package;

use work.zz_bf_uvvm_svpo_config.all;
package bf_uvvm_svpo_methods is
  impure function make(d : integer := shared_dest) return integer;
end package;

package body bf_uvvm_svpo_methods is
  impure function make(d : integer := shared_dest) return integer is
  begin
    return d * 3;
  end function;
end package body;

use work.bf_uvvm_svpo_methods.all;
package aa_bf_uvvm_svpo_user is
  signal S : integer := make;
end package;

use work.aa_bf_uvvm_svpo_user.all;
entity bf_uvvm_shared_variable_package_order is
end entity;

architecture t of bf_uvvm_shared_variable_package_order is
begin
  process
  begin
    assert S = 21 report "FAIL: initial value " & integer'image(S) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
