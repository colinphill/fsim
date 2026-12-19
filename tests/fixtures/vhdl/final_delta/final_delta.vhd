-- SPDX-License-Identifier: Apache-2.0
-- A clocked design whose last time step has three delta cycles after its
-- first: the end of the run reports that step's last delta, whichever engine
-- ran it (the kernel runs these time steps ahead of the scheduler).
entity final_delta is
  generic (stops : boolean := true);
end entity;

use std.env.all;

architecture sim of final_delta is
  signal clk : bit := '0';
  signal a, b, c : integer := 0;
begin
  process
  begin
    for i in 1 to 500 loop
      wait for 5 ns;
      clk <= not clk;
    end loop;
    wait;
  end process;
  process (clk) begin a <= a + 1; end process;
  b <= a;
  c <= b;
  process (c)
  begin
    if c = 500 then
      report "last " & integer'image(c);
      if stops then
        finish;
      end if;
    end if;
  end process;
end architecture;
