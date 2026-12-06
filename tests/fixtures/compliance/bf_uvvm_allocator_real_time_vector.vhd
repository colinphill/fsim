-- fsim: top=bf_uvvm_allocator_real_time_vector(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Allocators of the predefined REAL_VECTOR and TIME_VECTOR (IEEE 1076-2008
-- 16.3, 9.3.7): `new T` creates an object of the constrained subtype T, each
-- element at its type's 'LEFT (6.4.2.3); `new T'(v)` takes the bounds of v.
-- UVVM rand_pkg: priv_real_constraints := (ran_incl => new
-- t_null_range_real_vec, val_incl => new t_null_real_vector, ...).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_allocator_real_time_vector_pkg is
  type t_real_vector_ptr is access real_vector;
  type t_time_vector_ptr is access time_vector;
  subtype t_null_real_vector is real_vector(1 to 0);
  type t_real_constraints is record
    val_incl : t_real_vector_ptr;
    weighted : boolean;
  end record;
end package;
use work.bf_uvvm_allocator_real_time_vector_pkg.all;
entity bf_uvvm_allocator_real_time_vector is
end entity;
architecture t of bf_uvvm_allocator_real_time_vector is
begin
  process
    variable c   : t_real_constraints := (val_incl => new t_null_real_vector, weighted => false);
    variable r3  : t_real_vector_ptr  := new real_vector(1 to 3);
    variable t2  : t_time_vector_ptr  := new time_vector(0 to 1);
    variable old : t_real_vector_ptr;
  begin
    assert c.val_incl'length = 0 report "FAIL null" severity failure;
    assert r3'length = 3 and r3(1) = real'left report "FAIL real default" severity failure;
    assert t2'length = 2 and t2(0) = time'left report "FAIL time default" severity failure;
    r3(2) := 2.5;
    t2(1) := 3 ns;
    assert r3(2) = 2.5 and t2(1) = 3 ns report "FAIL write" severity failure;
    old := c.val_incl;
    c.val_incl := new real_vector'(old.all & 1.25);
    deallocate(old);
    old := c.val_incl;
    c.val_incl := new real_vector'(old.all & 4.0);
    deallocate(old);
    assert c.val_incl'length = 2 report "FAIL append length" severity failure;
    assert c.val_incl(c.val_incl'left) = 1.25 and c.val_incl(c.val_incl'right) = 4.0
      report "FAIL append values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
