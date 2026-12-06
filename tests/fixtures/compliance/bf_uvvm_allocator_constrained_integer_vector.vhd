-- fsim: top=bf_uvvm_allocator_constrained_integer_vector(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An allocator without an initial value creates an object of the subtype its
-- subtype indication denotes (IEEE 1076-2008 9.3.7): `new t_null_iv` with
-- subtype t_null_iv is integer_vector(1 to 0), `new integer_vector(1 to 3)`
-- and `new T` of a constrained subtype of a user array of INTEGER. UVVM
-- rand_pkg: priv_int_constraints := (ran_incl => new t_null_range_int_vec,
-- val_incl => new t_null_integer_vector, ...).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_allocator_constrained_integer_vector_pkg is
  type t_range_int is record
    min_value : integer;
    max_value : integer;
  end record;
  type t_range_int_vec is array (natural range <>) of t_range_int;
  type t_range_int_vec_ptr is access t_range_int_vec;
  type t_integer_vector_ptr is access integer_vector;
  type t_int_constraints is record
    ran_incl        : t_range_int_vec_ptr;
    val_incl        : t_integer_vector_ptr;
    weighted_config : boolean;
  end record;
  subtype t_null_integer_vector is integer_vector(1 to 0);
  subtype t_null_range_int_vec is t_range_int_vec(1 to 0);
  type t_myvec is array (natural range <>) of integer;
  subtype t_myvec3 is t_myvec(0 to 2);
  type t_myvec_ptr is access t_myvec;
  subtype t_iv3 is integer_vector(1 to 3);
end package;
use work.bf_uvvm_allocator_constrained_integer_vector_pkg.all;
entity bf_uvvm_allocator_constrained_integer_vector is
end entity;
architecture t of bf_uvvm_allocator_constrained_integer_vector is
begin
  process
    variable c  : t_int_constraints := (ran_incl => new t_null_range_int_vec,
                                        val_incl => new t_null_integer_vector,
                                        weighted_config => false);
    variable p3 : t_integer_vector_ptr := new integer_vector(1 to 3);
    variable q3 : t_integer_vector_ptr := new t_iv3;
    variable m3 : t_myvec_ptr := new t_myvec3;
    variable old : t_integer_vector_ptr;
  begin
    assert c.val_incl'length = 0 and c.ran_incl'length = 0
      report "FAIL null" severity failure;
    assert p3'length = 3 and p3'left = 1 report "FAIL p3" severity failure;
    assert q3'length = 3 and q3'right = 3 report "FAIL q3" severity failure;
    assert m3'length = 3 and m3'left = 0 report "FAIL m3" severity failure;
    p3(2) := 7;
    m3(2) := 9;
    assert p3(2) = 7 and m3(2) = 9 report "FAIL write" severity failure;
    old := c.val_incl;
    c.val_incl := new integer_vector'(old.all & 5);
    deallocate(old);
    assert c.val_incl'length = 1 and c.val_incl(c.val_incl'left) = 5
      report "FAIL append" severity failure;
    c := (ran_incl => new t_null_range_int_vec,
          val_incl => new integer_vector'(1, 2), weighted_config => true);
    assert c.val_incl'length = 2 and c.weighted_config report "FAIL c2" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
