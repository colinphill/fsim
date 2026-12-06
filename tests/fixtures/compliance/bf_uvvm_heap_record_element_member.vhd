-- fsim: top=bf_uvvm_heap_record_element_member(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An element of a record element of an array an access value designates
-- (IEEE 1076-2008 8.1, 8.3, 8.4): read through an access-typed element of a
-- record (`r.p(i).min_value`, implicitly dereferenced), and assigned on its
-- own (`p(1).min_value := ...`, also nested `p(0).inner.code := ...`), the
-- other elements unchanged. UVVM rand_pkg:
-- MAXIMUM(length, find_leftmost(priv_uns_constraints.ran_incl(i).min_value,
-- '1') + 1).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_uvvm_heap_record_element_member is end entity;
architecture a of bf_uvvm_heap_record_element_member is
  type t_inner is record
    code : integer;
    flag : boolean;
  end record;
  type t_range_uns is record
    min_value : unsigned(127 downto 0);
    max_value : unsigned(127 downto 0);
    inner     : t_inner;
  end record;
  type t_vec is array (natural range <>) of t_range_uns;
  type t_ptr is access t_vec;
  type t_cons is record
    p : t_ptr;
  end record;
begin
  process
    variable p : t_ptr;
    variable r : t_cons;
    variable n : integer;
    variable total : integer := 0;
  begin
    p := new t_vec(0 to 2);
    for i in p'range loop
      p(i) := (to_unsigned(0, 128), to_unsigned(1, 128), (-1, false));
    end loop;
    p(1).min_value := to_unsigned(37, 128);
    p(2).max_value := shift_left(to_unsigned(1, 128), 100);
    p(0).inner.code := -42;
    p(2).inner.flag := true;
    r.p := p;
    assert p(1).max_value = 1 report "FAIL neighbour" severity failure;
    assert p(1).inner = (-1, false) report "FAIL neighbour record" severity failure;
    assert p(0).inner.code = -42 report "FAIL nested" severity failure;
    assert not p(0).inner.flag report "FAIL nested neighbour" severity failure;
    assert p(2).inner = (-1, true) report "FAIL nested flag" severity failure;
    for i in 0 to r.p'length - 1 loop
      n := maximum(3, find_leftmost(r.p(i).min_value, '1') + 1);
      total := total + n;
      n := find_leftmost(r.p(i).max_value, '1');
      total := total + n;
    end loop;
    -- min: 3, 6, 3; max: 0, 0, 100.
    assert total = 112 report "FAIL total " & integer'image(total) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
