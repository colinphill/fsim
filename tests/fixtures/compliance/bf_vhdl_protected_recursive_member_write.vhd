-- fsim: top=bf_vhdl_protected_recursive_member_write(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.6.2, 4.2.2.1: a private procedure of a protected body
-- calling itself (UVVM func_cov_pkg add_bins_recursive) updates the object's
-- variable at each level; every write is the object's, so the count after
-- add(n) grows by 2**n. fsim lost the writes of a recursive activation (the
-- caller's frame restore put back its stale cached member). nvc 1.23.1 and
-- Vivado xsim 2025.2.1: PASS.
package bf_prmw_pkg is
  type t_counter is protected
    procedure add(constant depth : in natural);
    impure function get return natural;
  end protected;
end package;
package body bf_prmw_pkg is
  type t_counter is protected body
    variable priv_count : natural := 0;
    procedure add_recursive(constant level : in integer; constant depth : in natural) is
    begin
      for i in 0 to 1 loop
        if level = depth - 1 then
          priv_count := priv_count + 1;
        else
          add_recursive(level + 1, depth);
        end if;
      end loop;
    end procedure;
    procedure add(constant depth : in natural) is
    begin
      add_recursive(0, depth);
    end procedure;
    impure function get return natural is
    begin
      return priv_count;
    end function;
  end protected body;
end package body;
use work.bf_prmw_pkg.all;
entity bf_vhdl_protected_recursive_member_write is end entity;
architecture a of bf_vhdl_protected_recursive_member_write is
  shared variable c : t_counter;
begin
  process
  begin
    c.add(1);
    report "after depth 1: " & integer'image(c.get);
    c.add(2);
    report "after depth 2: " & integer'image(c.get);
    c.add(3);
    report "after depth 3: " & integer'image(c.get);
    assert c.get = 2 + 4 + 8 report "fail" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
