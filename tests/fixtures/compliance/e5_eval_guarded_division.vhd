-- fsim: top=e5_eval_guarded_division(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.7, 5.2.3.1: a division by zero is an error of the
-- evaluation of the operation ("an error if the operation cannot deliver the
-- correct result"). With N => 0 each division below has the static divisor
-- zero but is never evaluated: under `if N /= 0` in a process statement
-- part, under `if false`, and in a function that is never called. The
-- design is legal and prints PASS. Vivado xsim 2025.2.1 accepts it too.
entity e5_eval_guarded_division_child is
  generic (N : integer := 2);
  port (done : out boolean);
end entity;

architecture test of e5_eval_guarded_division_child is
  function never_called return integer is
  begin
    return 10 / N;
  end function;
begin
  process
    variable k : integer := -1;
  begin
    if N /= 0 then
      k := 10 / N;
    end if;
    if false then
      k := 1 / 0;
    end if;
    assert k = -1 report "guarded division evaluated" severity failure;
    done <= true;
    wait;
  end process;
end architecture;

entity e5_eval_guarded_division is
end entity;

architecture test of e5_eval_guarded_division is
  signal done : boolean := false;
begin
  u : entity work.e5_eval_guarded_division_child generic map (N => 0)
    port map (done => done);
  process
  begin
    wait for 1 ns;
    assert done report "child did not run" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
