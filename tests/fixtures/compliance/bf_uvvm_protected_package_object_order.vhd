-- fsim: top=bf_uvvm_protected_package_object_order(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A package signal's initial value is evaluated when the package is
-- elaborated (IEEE 1076-2008 14.4.2.5, 14.2); the function it calls may name
-- a method of a shared variable of another package elaborated before it, in
-- a branch the evaluation does not take (14.4.1 forbids only evaluating such
-- a call). The packages are named so that the user's sorts first. UVVM
-- vvc_methods_pkg: signal VVCT : ... := set_vvc_target_defaults(...), whose
-- alert() names the protected priv_global_hierarchy_tree.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package zz_bf_uvvm_ppoo_counter is
  type t_counter is protected
    procedure bump;
    impure function count return natural;
  end protected;
end package;

package body zz_bf_uvvm_ppoo_counter is
  type t_counter is protected body
    variable priv_count : natural := 0;
    procedure bump is
    begin
      priv_count := priv_count + 1;
    end procedure;
    impure function count return natural is
    begin
      return priv_count;
    end function;
  end protected body;
end package body;

use work.zz_bf_uvvm_ppoo_counter.all;
package zz_bf_uvvm_ppoo_tree is
  shared variable shared_counter : t_counter;
end package;

use work.zz_bf_uvvm_ppoo_counter.all;
use work.zz_bf_uvvm_ppoo_tree.all;
package zz_bf_uvvm_ppoo_methods is
  procedure alert(msg : string);
  impure function make(n : string) return integer;
end package;

package body zz_bf_uvvm_ppoo_methods is
  procedure alert(msg : string) is
  begin
    if shared_counter.count > 0 then
      report msg;
    end if;
    shared_counter.bump;
  end procedure;

  impure function make(n : string) return integer is
  begin
    if n'length > 100 then
      alert("too long");
    end if;
    return n'length;
  end function;
end package body;

use work.zz_bf_uvvm_ppoo_methods.all;
package aa_bf_uvvm_ppoo_user is
  signal S : integer := make("abc");
end package;

use work.aa_bf_uvvm_ppoo_user.all;
use work.zz_bf_uvvm_ppoo_methods.all;
use work.zz_bf_uvvm_ppoo_tree.all;
entity bf_uvvm_protected_package_object_order is
end entity;

architecture t of bf_uvvm_protected_package_object_order is
begin
  process
  begin
    assert S = 3 report "FAIL: initial value " & integer'image(S) severity failure;
    alert("first");
    alert("second");
    assert shared_counter.count = 2
      report "FAIL: count " & integer'image(shared_counter.count) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
