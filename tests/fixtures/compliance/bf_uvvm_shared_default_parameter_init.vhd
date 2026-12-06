-- fsim: top=bf_uvvm_shared_default_parameter_init(t) std=2008 compat=legacy-unprotected-shared-variable
-- SPDX-License-Identifier: Apache-2.0
-- A signal's initial value is evaluated when its declaration is elaborated
-- (IEEE 1076-2008 14.4.2.5). Here it calls a function that calls a procedure
-- whose default parameter names a legacy unprotected shared variable of
-- another package, which was elaborated before (14.2): the read takes that
-- variable's initial value (owner 12-04, legacy elaboration reads). UVVM
-- vvc_methods_pkg: signal CLOCK_GENERATOR_VVCT := set_vvc_target_defaults(..),
-- whose log() defaults log_destination to shared_default_log_destination.
-- Both a package signal and an architecture signal.
-- nvc 1.23.1 (-a --relaxed) and Vivado xsim 2025.2.1 pass.
package bf_uvvm_shared_default_parameter_init_cfg is
  type t_dest is (CONSOLE_ONLY, CONSOLE_AND_LOG);
  shared variable shared_dest : t_dest := CONSOLE_AND_LOG;
end package;

use work.bf_uvvm_shared_default_parameter_init_cfg.all;
package bf_uvvm_shared_default_parameter_init_log is
  procedure note(constant msg : string; variable seen : out t_dest;
                 constant dest : in t_dest := shared_dest);
  impure function make(n : string) return integer;
end package;

package body bf_uvvm_shared_default_parameter_init_log is
  procedure note(constant msg : string; variable seen : out t_dest;
                 constant dest : in t_dest := shared_dest) is
  begin
    seen := dest;
  end procedure;

  impure function make(n : string) return integer is
    variable seen : t_dest;
  begin
    note(n, seen);
    return n'length * 10 + t_dest'pos(seen);
  end function;
end package body;

use work.bf_uvvm_shared_default_parameter_init_log.all;
package bf_uvvm_shared_default_parameter_init_vvc is
  signal PKG_S : integer := make("abc");
end package;

use work.bf_uvvm_shared_default_parameter_init_log.all;
use work.bf_uvvm_shared_default_parameter_init_vvc.all;
entity bf_uvvm_shared_default_parameter_init is
end entity;

architecture t of bf_uvvm_shared_default_parameter_init is
  signal arch_s : integer := make("de");
begin
  process
  begin
    assert PKG_S = 31 report "FAIL: package signal " & integer'image(PKG_S) severity failure;
    assert arch_s = 21 report "FAIL: architecture signal " & integer'image(arch_s) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
