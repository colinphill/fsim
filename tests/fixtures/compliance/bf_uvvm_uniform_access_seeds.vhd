-- fsim: top=bf_uvvm_uniform_access_seeds(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.2 (MATH_REAL) UNIFORM, IEEE 1076-2019 4.2.2.1, 8.3: the SEED1
-- and SEED2 actuals may be elements of an object an access value
-- designates (`node.seeds(0)`); UNIFORM updates those elements, and the
-- access value itself is untouched. UVVM protected_types_pkg t_seeds keeps
-- its seeds in a linked list and calls
-- `uniform(v_node.seeds_id.seeds(0), v_node.seeds_id.seeds(1), v_rand)`;
-- the access value was taken for the seed and overwritten (FSIM-RUN-CHECK
-- null, stale or foreign handle at the next dereference).
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.math_real.all;

package bf_uvvm_uniform_access_seeds_pkg is
  type t_pos2 is array (0 to 1) of positive;
  type t_item;
  type t_ptr is access t_item;
  type t_item is record
    seeds     : t_pos2;
    next_item : t_ptr;
  end record;
  type t_seeds is protected
    procedure next_seeds(seeds : inout t_pos2);
  end protected;
end package;

package body bf_uvvm_uniform_access_seeds_pkg is
  type t_seeds is protected body
    variable head : t_ptr;
    procedure next_seeds(seeds : inout t_pos2) is
      variable node : t_ptr;
      variable r    : real;
    begin
      if head = null then
        head := new t_item'(seeds => (1, 2), next_item => null);
      end if;
      node := head;
      uniform(node.seeds(0), node.seeds(1), r);
      seeds(0) := node.seeds(0);
      seeds(1) := node.seeds(1);
    end procedure;
  end protected body;
end package body;

library ieee;
use ieee.math_real.all;
use work.bf_uvvm_uniform_access_seeds_pkg.all;

entity bf_uvvm_uniform_access_seeds is
end entity;

architecture test of bf_uvvm_uniform_access_seeds is
  shared variable shared_seeds : t_seeds;
begin
  -- Seeds held by an access value of the process itself.
  local_list : process
    variable node : t_ptr := new t_item'(seeds => (1, 2), next_item => null);
    variable kept : t_ptr;
    variable r    : real;
  begin
    kept := node;
    uniform(node.seeds(0), node.seeds(1), r);
    assert node = kept report "FAIL access value changed" severity failure;
    assert node.seeds(0) = 40014 and node.seeds(1) = 81384
      report "FAIL local seeds " & integer'image(node.seeds(0)) & " "
        & integer'image(node.seeds(1))
      severity failure;
    wait;
  end process;

  -- Seeds held in elements of a local array (written back after the call).
  local_array : process
    variable seeds : t_pos2 := (1, 2);
    variable r     : real;
  begin
    uniform(seeds(0), seeds(1), r);
    assert seeds(0) = 40014 and seeds(1) = 81384
      report "FAIL array seeds " & integer'image(seeds(0)) & " "
        & integer'image(seeds(1))
      severity failure;
    wait;
  end process;

  -- Seeds in a protected object's list, from two processes in turn.
  first : process
    variable s : t_pos2 := (1, 1);
  begin
    shared_seeds.next_seeds(s);
    assert s(0) = 40014 and s(1) = 81384
      report "FAIL first seeds " & integer'image(s(0)) & " "
        & integer'image(s(1))
      severity failure;
    wait;
  end process;

  second : process
    variable s : t_pos2 := (1, 1);
  begin
    wait for 1 ns;
    shared_seeds.next_seeds(s);
    assert s(0) = 1601120196 and s(1) = 1164194329
      report "FAIL second seeds " & integer'image(s(0)) & " "
        & integer'image(s(1))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
