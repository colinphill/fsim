-- fsim: top=bf_vhdl_assigned_value_side_effects std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An assignment to a part of an object changes that part alone (IEEE 1076-2008 10.6.2.1): what a function called in the
-- assigned expression writes to the object's other elements is kept.
entity bf_vhdl_assigned_value_side_effects is end entity;
architecture sim of bf_vhdl_assigned_value_side_effects is
  type rows is array (natural range <>) of integer_vector;
begin
  process
    type pointer is access integer_vector;
    type holder is record count : integer; v : integer_vector; end record;
    type holder_pointer is access holder;
    type pair is record a, b : integer; end record;
    type pairs is array (natural range <>) of pair;
    type pairs_pointer is access pairs;
    variable p : pointer := new integer_vector'(0, 0, 0, 0);
    variable r : holder_pointer := new holder'(0, (0, 0, 0, 0));
    variable q : pairs_pointer := new pairs'((0, 0), (0, 0));
    impure function one(n : integer) return integer is
    begin
      p(0) := p(0) + 1;
      r.v(0) := r.v(0) + 1;
      q(0).a := q(0).a + 1;
      q(1).b := q(1).b + 1;
      return n;
    end function;
    impure function two(n : integer) return integer_vector is
      variable result : integer_vector(0 to n - 1) := (others => one(5));
    begin
      return result;
    end function;
    procedure local_rows(n : natural) is
      variable m : rows(0 to 1)(0 to n) := (others => (others => 0));
      impure function change(size : natural) return integer_vector is
        variable result : integer_vector(0 to size - 1) := (others => 6);
      begin
        m(0)(0) := 4;
        m(1)(n) := 8;
        return result;
      end function;
    begin
      m(0)(1 to 2) := change(2);
      assert m(0) = (4, 6, 6, 0) and m(1) = (0, 0, 0, 8) severity failure;
      m(0) := change(n + 1);
      assert m(0) = (6, 6, 6, 6) severity failure;
    end procedure;
  begin
    p(1) := one(9);
    assert p.all = (1, 9, 0, 0) severity failure;
    r.v(1) := one(9);
    assert r.v = (2, 9, 0, 0) severity failure;
    q(0).b := one(7);
    assert q(0) = (3, 7) and q(1) = (0, 3) severity failure;
    p(1 to 2) := two(2);
    assert p(1 to 3) = (5, 5, 0) and p(0) = r.v(0) and p(0) > 3 severity failure;
    r.v(2 to 3) := two(2);
    assert r.v(1 to 3) = (9, 5, 5) and p(0) = r.v(0) severity failure;
    local_rows(3);
    report "PASS";
    wait;
  end process;
end architecture;
