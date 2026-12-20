-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 line=19 lines=12-22
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 line=41 lines=25-45
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 line=56 lines=48-60
-- fsim-expect: FSIM-VHDL-NAME-002 std=2008 line=76 lines=63-78
-- fsim-expect: FSIM-VHDL-NAME-003 std=2008 line=89 lines=81-91
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 line=99 lines=94-103
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 line=111 lines=106-113
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 7 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== n01_undeclared_call_in_uncalled_subprogram ====
-- IEEE 1076-2019 12.3/12.4: every name is resolved at analysis, whether or not the subprogram is ever called.
-- Expected: FSIM-VHDL-NAME-001 at line 9 (no visible declaration of "no_such_function").
entity n01 is
end entity;
architecture a of n01 is
  function never_called(x : integer) return integer is
  begin
    return no_such_function(x);
  end function;
begin
end architecture;

-- ==== n02_process_use_scope ====
-- IEEE 1076-2019 12.4: a use clause in a process declarative part makes names visible only in that process.
-- Expected: FSIM-VHDL-NAME-001 at line 18 (sibling process p2 does not see KP).
package pk is
  constant KP : integer := 3;
end package;
entity n02 is
end entity;
architecture a of n02 is
begin
  p1 : process
    use work.pk.all;
    variable v : integer := KP;
  begin
    wait;
  end process;
  p2 : process
    variable w : integer := KP;
  begin
    wait;
  end process;
end architecture;

-- ==== n03_use_effective_after ====
-- IEEE 1076-2019 12.4: a use clause has effect only after it in the declarative part.
-- Expected: FSIM-VHDL-NAME-001 at line 10 (KQ used before the use clause).
package pq is
  constant KQ : integer := 3;
end package;
entity n03 is
end entity;
architecture a of n03 is
  constant before : integer := KQ;
  use work.pq.all;
  constant late : integer := KQ;
begin
end architecture;

-- ==== n04_ambiguous ====
-- IEEE 1076-2019 12.4: two use-visible homographs that are not overloadable hide each other.
-- Expected: FSIM-VHDL-NAME-002 at line 15 (K is potentially visible from p1 and p2).
package p1 is
  constant K : integer := 1;
end package;
package p2 is
  constant K : integer := 2;
end package;
use work.p1.all;
use work.p2.all;
entity n04a is
end entity;
architecture a of n04a is
  constant c : integer := K;
begin
end architecture;

-- ==== n06_expanded_missing ====
-- IEEE 1076-2019 8.3: the selected name work.p1.missing has no such declaration in p1.
-- Expected: FSIM-VHDL-NAME-003 at line 10.
package p1_c8 is
  constant K : integer := 1;
end package;
entity n06a is
end entity;
architecture a of n06a is
  constant c : integer := work.p1_c8.missing;
begin
end architecture;

-- ==== n07_visible_after_declaration ====
-- IEEE 1076-2019 12.3: a declaration is visible only after its end (self-reference in its initializer is not visible).
-- Expected: FSIM-VHDL-NAME-001 at line 7 (c uses itself) and line 8 (d uses later e).
entity n07 is
end entity;
architecture a of n07 is
  constant c : integer := c + 1;
  constant d : integer := e;
  constant e : integer := 1;
begin
end architecture;

-- ==== n10_ieee_without_library_clause ====
-- IEEE 1076-2019 13.2: only STD and WORK are implicitly visible library logical names; IEEE needs a library clause.
-- Expected: FSIM-VHDL-NAME-001 at line 7 (no visible declaration of "ieee").
entity n10 is
end entity;
architecture a of n10 is
  signal s : ieee.std_logic_1164.std_logic;
begin
end architecture;
