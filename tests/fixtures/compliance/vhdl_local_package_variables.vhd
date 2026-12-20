-- fsim: top=vhdl_local_package_variables(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.7: a package declared in a process statement or a
-- subprogram body may declare (non-shared) variables; they are variables of
-- that process or subprogram. 4.8: a package body that is a declarative
-- item may declare variables too. Each package is elaborated in its place in
-- the declarative part, its body in its own place, and each object
-- declaration in declaration order (14.4.2.1, 14.4.2.5); a subprogram's
-- declarative part is elaborated each time it is called (14.6), so each
-- activation, recursive ones included, has its own package variables, while
-- a process's variables keep their values across its activations (11.3).
-- Their names are visible by selection and through a use clause (12.3,
-- 12.4). The expected values are derived from these clauses; Vivado xsim
-- 2025.2 does not simulate local packages ("not supported yet for
-- simulation"), so they are not verified on a commercial simulator.
entity vhdl_local_package_variables is
end entity;

architecture a of vhdl_local_package_variables is
  -- A fresh package variable on each call (14.6).
  function accumulate (n : integer) return integer is
    package cpkg is
      variable acc : integer := 100;
    end package;
    use cpkg.all;
  begin
    cpkg.acc := cpkg.acc + n;
    acc := acc + 1;
    return cpkg.acc;
  end function;

  -- Each recursive activation has its own rpkg.mine: the inner calls do
  -- not change the value this activation stored before them.
  function depth_sum (n : integer) return integer is
    package rpkg is
      variable mine : integer := -1;
    end package;
    variable inner : integer;
  begin
    rpkg.mine := n;
    if n > 0 then
      inner := depth_sum(n - 1);
    else
      inner := 0;
    end if;
    return rpkg.mine + inner;
  end function;

  -- A package body variable of a function, initialized from the formal on
  -- each call and updated by a function of the package body.
  impure function body_state (n : integer) return integer is
    package spkg is
      impure function take return integer;
    end package;
    package body spkg is
      variable s : integer := n;
      impure function take return integer is
      begin
        s := s + 1;
        return s;
      end function;
    end package body;
    variable first : integer;
  begin
    first := spkg.take;
    return first + spkg.take;
  end function;

  -- A procedure's package variable, initialized on each call.
  procedure bump_twice (x : inout integer) is
    package qpkg is
      variable step : integer := 3;
    end package;
  begin
    x := x + qpkg.step;
    qpkg.step := qpkg.step * 2;
    x := x + qpkg.step;
  end procedure;
begin
  process
    package init_pkg is
      function seed (x : integer) return integer;
    end package;
    package body init_pkg is
      function seed (x : integer) return integer is
      begin
        return 10 * x;
      end function;
    end package body;
    package ppkg is
      -- The initial value calls a function of a package elaborated earlier.
      variable count : integer := init_pkg.seed(4);
      impure function next_hidden return integer;
    end package;
    package body ppkg is
      -- Elaborated after the package declaration: count is 40 here.
      variable hidden : integer := count + 2;
      impure function next_hidden return integer is
      begin
        hidden := hidden + 1;
        return hidden;
      end function;
    end package body;
    use ppkg.all;
    -- Elaborated after ppkg: reads count's initial value.
    variable later : integer := count + 1;
    variable v : integer := 0;
  begin
    assert ppkg.count = 40 report "ppkg.count /= 40" severity failure;
    assert later = 41 report "later /= 41" severity failure;
    ppkg.count := ppkg.count + 1;
    count := count + 1;
    assert ppkg.count = 42 report "ppkg.count /= 42" severity failure;
    assert count = 42 report "count /= 42" severity failure;
    assert ppkg.next_hidden = 43 report "next_hidden /= 43" severity failure;
    assert ppkg.next_hidden = 44 report "next_hidden /= 44" severity failure;
    -- The process's package variable keeps its value across activations.
    for i in 1 to 3 loop
      ppkg.count := ppkg.count + 10;
      wait for 1 ns;
    end loop;
    assert count = 72 report "count /= 72" severity failure;
    assert accumulate(2) = 103 report "accumulate(2) /= 103" severity failure;
    assert accumulate(5) = 106 report "accumulate(5) /= 106" severity failure;
    assert depth_sum(4) = 10 report "depth_sum(4) /= 10" severity failure;
    assert body_state(1) = 5 report "body_state(1) /= 5" severity failure;
    assert body_state(10) = 23 report "body_state(10) /= 23" severity failure;
    bump_twice(v);
    assert v = 9 report "bump_twice: v /= 9" severity failure;
    bump_twice(v);
    assert v = 18 report "bump_twice: v /= 18" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
