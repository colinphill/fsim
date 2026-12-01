-- fsim: top=be1_vhdl_protected_objects_per_instance(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.4.2.4, 14.4.2.1, 14.5.3: every elaborated instance and
-- every iteration of a loop generate has its own protected objects (shared
-- variables, process variables, variable ports' actuals): objects are never
-- shared across occurrences that declare them through one declaration.
package be1_counter_pkg is
  type counter is protected
    procedure add(n : integer);
    impure function value return integer;
  end protected counter;
end package be1_counter_pkg;

package body be1_counter_pkg is
  type counter is protected body
    variable total : integer := 0;
    procedure add(n : integer) is
    begin
      total := total + n;
    end procedure add;
    impure function value return integer is
    begin
      return total;
    end function value;
  end protected body counter;
end package body be1_counter_pkg;

library work;
use work.be1_counter_pkg.all;
entity be1_protected_user is
  generic (step : integer);
  port (done : out integer);
end entity be1_protected_user;

architecture a of be1_protected_user is
  shared variable shared_count : counter;
begin
  -- The process variable and the shared variable of this instance only.
  process
    variable local_count : counter;
  begin
    for k in 1 to 3 loop
      local_count.add(step);
      shared_count.add(step * 10);
      wait for 1 ns;
    end loop;
    done <= local_count.value * 1000 + shared_count.value;
    wait;
  end process;

  -- One object of each kind per iteration.
  g : for i in 1 to 2 generate
    shared variable iteration_count : counter;
  begin
    process
      variable iteration_local : counter;
    begin
      iteration_local.add(step + i);
      iteration_count.add(step * i);
      wait for 5 ns;
      assert iteration_local.value = step + i
        report "FAIL: generate process object shared, step "
          & integer'image(step) & " i " & integer'image(i)
          & " value " & integer'image(iteration_local.value)
        severity failure;
      assert iteration_count.value = step * i
        report "FAIL: generate shared object shared, step "
          & integer'image(step) & " i " & integer'image(i)
          & " value " & integer'image(iteration_count.value)
        severity failure;
      wait;
    end process;
  end generate g;
end architecture a;

library work;
use work.be1_counter_pkg.all;
entity be1_vhdl_protected_objects_per_instance is
end entity be1_vhdl_protected_objects_per_instance;

architecture a of be1_vhdl_protected_objects_per_instance is
  signal done1, done2, done3 : integer := 0;
begin
  u1 : entity work.be1_protected_user generic map (step => 1)
    port map (done => done1);
  u2 : entity work.be1_protected_user generic map (step => 2)
    port map (done => done2);
  gen : for j in 3 to 3 generate
    u3 : entity work.be1_protected_user generic map (step => j)
      port map (done => done3);
  end generate gen;

  process
  begin
    wait for 20 ns;
    -- Each instance: 3 adds of step locally, 3 of step*10 shared.
    if done1 = 3 * 1000 + 30 and done2 = 6 * 1000 + 60
      and done3 = 9 * 1000 + 90 then
      report "PASS";
    else
      report "FAIL: " & integer'image(done1) & " " & integer'image(done2)
        & " " & integer'image(done3) severity failure;
    end if;
    wait;
  end process;
end architecture a;
