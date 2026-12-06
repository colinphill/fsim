-- fsim: top=bf_uvvm_access_double_dereference_shaped(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A selected element whose prefix is itself an element of a designated
-- object is selected from the object that access value designates (IEEE
-- 1076-2008 8.3, 8.1): `p.parent.parent` has the subtype of the PARENT
-- element, here of a record with an unconstrained element (5.3.3), and is
-- compared with null by the predefined equality of its access type (9.2.3).
-- UVVM hierarchy_linked_list_pkg: starting_node_ptr.parent.parent = null.
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 reports "Attempting to dereference
-- a dangling (deallocated) access value" though nothing is deallocated (UVVM
-- does not support xsim 2025.2.1).
entity bf_uvvm_access_double_dereference_shaped is
end entity;
architecture t of bf_uvvm_access_double_dereference_shaped is
  type t_element;
  type t_element_ptr is access t_element;
  type t_element is record
    parent : t_element_ptr;
    name : string;
  end record;
  procedure chk(variable p : in t_element_ptr; variable r : out boolean) is
  begin
    r := p.parent.parent = null;
  end procedure;
begin
  process
    variable a, b : t_element_ptr;
    variable r : boolean;
  begin
    a := new t_element'(parent => null, name => "ab");
    b := new t_element'(parent => a, name => "cd");
    chk(b, r);
    assert r report "FAIL r" severity failure;
    if b.parent.parent /= null then report "FAIL 2" severity failure; end if;
    report "PASS";
    wait;
  end process;
end architecture;
