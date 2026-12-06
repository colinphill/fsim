-- fsim: top=bf_uvvm_protected_private_allocator_init(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.6.2, 6.4.2.4: the initial value of a protected object's
-- private variable may hold an allocator (UVVM rand_pkg:
-- `(ran_incl => new t_null_range_int_vec, ...)`). Its designated object
-- belongs to the object's heap, so the methods dereference and replace it,
-- whichever process calls them.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
package bf_uvvm_private_allocator_pkg is
  type t_vec is array (natural range <>) of integer;
  type t_vec_ptr is access t_vec;
  subtype t_null_vec is t_vec(1 to 0);
  type t_rec is record
    ran  : t_vec_ptr;
    flag : boolean;
  end record;
  type t_gen is protected
    procedure add(v : integer);
    impure function len return natural;
    impure function last return integer;
  end protected;
end package;

package body bf_uvvm_private_allocator_pkg is
  type t_gen is protected body
    variable priv : t_rec := (ran => new t_null_vec, flag => false);
    variable plain : t_vec_ptr := new t_vec'(1 => 42);

    procedure add(v : integer) is
      variable old : t_vec_ptr := priv.ran;
    begin
      priv.ran := new t_vec'(old.all & v);
      deallocate(old);
    end procedure;

    impure function len return natural is
    begin
      return priv.ran'length;
    end function;

    impure function last return integer is
    begin
      if priv.ran'length = 0 then
        return plain(1);
      end if;
      return priv.ran(priv.ran'high);
    end function;
  end protected body;
end package body;

use work.bf_uvvm_private_allocator_pkg.all;

entity bf_uvvm_protected_private_allocator_init is
end entity;

architecture test of bf_uvvm_protected_private_allocator_init is
  shared variable g : t_gen;
  signal a_done : boolean := false;
begin
  a : process
  begin
    assert g.len = 0 report "FAIL first length" severity failure;
    assert g.last = 42 report "FAIL plain initial object" severity failure;
    g.add(5);
    assert g.len = 1 report "FAIL length after add" severity failure;
    a_done <= true;
    wait;
  end process;

  b : process
  begin
    wait until a_done;
    g.add(7);
    assert g.len = 2 report "FAIL length in the other process" severity failure;
    assert g.last = 7 report "FAIL last in the other process" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
