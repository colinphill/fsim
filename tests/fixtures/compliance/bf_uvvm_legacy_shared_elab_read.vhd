-- fsim: top=bf_uvvm_legacy_shared_elab_read(t) std=2008 compat=legacy-unprotected-shared-variable
-- SPDX-License-Identifier: Apache-2.0
-- A legacy unprotected shared variable of a unit compiled with
-- legacy-unprotected-shared-variable keeps the VHDL-1993 rules: 1076-1993
-- 12.3 has no rule against reading a shared variable while a declarative item
-- is elaborated (the 1076-2000/2008/2019 14.4.1 rule is for protected shared
-- variables), so elaboration reads its initial value (owner 12-04). UVVM
-- (spec_cov_pkg, error_injection_slv) sizes a type and initializes process
-- variables this way. nvc 1.23.1 --relaxed and Vivado xsim 2025.2.1 pass
-- (both warn that the shared variable is not of a protected type).
package bf_uvvm_legacy_shared_elab_read_cfg is
  type t_cfg is record
    width : natural;
    seed  : integer;
  end record;
  type t_cfg_array is array (0 to 1) of t_cfg;
  shared variable cfg  : t_cfg       := (width => 4, seed => 7);
  shared variable cfgs : t_cfg_array := ((1, 2), (3, 5));
end package;

use work.bf_uvvm_legacy_shared_elab_read_cfg.all;
package bf_uvvm_legacy_shared_elab_read_p is
  type t_slots is array (0 to cfg.width - 1) of integer;
end package;

use work.bf_uvvm_legacy_shared_elab_read_cfg.all;
use work.bf_uvvm_legacy_shared_elab_read_p.all;
entity bf_uvvm_legacy_shared_elab_read is
end entity;

architecture t of bf_uvvm_legacy_shared_elab_read is
begin
  process
    variable slots : t_slots := (others => 0);
    variable seed  : integer := cfg.seed;
    variable copy  : t_cfg   := cfgs(1);
  begin
    assert slots'length = 4 report "FAIL: type bound" severity failure;
    assert seed = 7 report "FAIL: record element initializer" severity failure;
    assert copy.width = 3 and copy.seed = 5
      report "FAIL: indexed initializer" severity failure;
    -- A later write does not change what elaboration read.
    cfg.seed := 11;
    assert seed = 7 and cfg.seed = 11 report "FAIL: after write" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
