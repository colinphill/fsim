-- fsim: top=k3_user_guard_signal(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 11.6: the signal GUARD of a guarded assignment is a block's
-- implicit GUARD or an explicitly declared signal of type BOOLEAN visible at
-- the assignment. Here a user signal GUARD drives:
--   q1  a guarded assignment outside any block;
--   q2  a guarded assignment in a nested block without a guard condition,
--       where the outer user GUARD is visible (12.3);
-- and in a guarded block the block's implicit GUARD (11.2) hides the user
-- GUARD (12.3: an inner homograph hides the outer one), so q3 follows EN.
-- The targets are unguarded, so each equivalent process is
-- `if GUARD then <assignment> end if;` sensitive to GUARD and D (11.6 d, e).
--   1 ns: GUARD false, EN false, D = 5          -> q1 = q2 = q3 = 0
--   2 ns: GUARD rose at 1 ns                    -> q1 = q2 = 5, q3 = 0
--   3 ns: D = 6 at 2 ns, GUARD true             -> q1 = q2 = 6, q3 = 0
--   5 ns: GUARD false and EN true at 3 ns, D = 7 at 4 ns
--                                               -> q1 = q2 = 6, q3 = 7
entity k3_user_guard_signal is
end entity;

architecture t of k3_user_guard_signal is
  signal guard : boolean := false;
  signal en : boolean := false;
  signal d : integer := 0;
  signal q1, q2, q3 : integer := 0;
  signal ok : boolean := true;
begin
  q1 <= guarded d;

  plain : block
  begin
    q2 <= guarded d;
  end block;

  guarded_block : block (en)
  begin
    q3 <= guarded d;
  end block;

  process
    procedure check (constant at_ns : in integer;
                     constant e1, e2, e3 : in integer) is
    begin
      if q1 /= e1 or q2 /= e2 or q3 /= e3 then
        report "at " & integer'image(at_ns) & " ns: q1=" & integer'image(q1)
          & " q2=" & integer'image(q2) & " q3=" & integer'image(q3)
          severity failure;
        ok <= false;
      end if;
    end procedure;
  begin
    d <= 5;
    wait for 1 ns;
    check(1, 0, 0, 0);
    guard <= true;
    wait for 1 ns;
    check(2, 5, 5, 0);
    d <= 6;
    wait for 1 ns;
    check(3, 6, 6, 0);
    guard <= false;
    en <= true;
    wait for 1 ns;
    d <= 7;
    wait for 1 ns;
    check(5, 6, 6, 7);
    wait for 0 ns;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
