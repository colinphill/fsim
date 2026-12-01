-- fsim: top=be1_vhdl2019_variable_port_per_instance(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.2, 6.5.6.3: a variable port of a protected type
-- denotes the shared variable associated with it in that instance; two
-- instances of one entity bound to different shared variables update their
-- own actuals only.
package be1_vport_pkg is
  type tally is protected
    procedure add(n : integer);
    impure function value return integer;
  end protected tally;
end package be1_vport_pkg;

package body be1_vport_pkg is
  type tally is protected body
    variable total : integer := 0;
    procedure add(n : integer) is
    begin
      total := total + n;
    end procedure add;
    impure function value return integer is
    begin
      return total;
    end function value;
  end protected body tally;
end package body be1_vport_pkg;

library work;
use work.be1_vport_pkg.all;
entity be1_vport_user is
  generic (step : integer);
  port (variable t : inout tally);
end entity be1_vport_user;

architecture a of be1_vport_user is
begin
  process
  begin
    t.add(step);
    wait for 1 ns;
    t.add(step);
    wait;
  end process;
end architecture a;

library work;
use work.be1_vport_pkg.all;
entity be1_vhdl2019_variable_port_per_instance is
end entity be1_vhdl2019_variable_port_per_instance;

architecture a of be1_vhdl2019_variable_port_per_instance is
  shared variable left_tally, right_tally : tally;
begin
  u1 : entity work.be1_vport_user generic map (step => 3)
    port map (t => left_tally);
  u2 : entity work.be1_vport_user generic map (step => 5)
    port map (t => right_tally);
  process
  begin
    wait for 10 ns;
    if left_tally.value = 6 and right_tally.value = 10 then
      report "PASS";
    else
      report "FAIL: " & integer'image(left_tally.value) & " "
        & integer'image(right_tally.value) severity failure;
    end if;
    wait;
  end process;
end architecture a;
