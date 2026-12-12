-- SPDX-License-Identifier: Apache-2.0
use work.calc_pkg.all;

entity tb is
end entity;

architecture sim of tb is
begin
  process
    variable total : integer := 0;
    variable local : integer := 0;
  begin
    for i in 1 to 4 loop
      accumulate(total, i);
    end loop;
    bump(3);
    bump(4);
    push_twice(5);
    count_local(4, local);
    log_value(total);
    report "RESULT total=" & integer'image(total) & " ticks="
      & integer'image(with_ticks(1)) & " counter="
      & integer'image(counter.get) & " pair=" & integer'image(pair_sum(1))
      & " stack=" & integer'image(stack.total) & " local=" & integer'image(local);
    wait;
  end process;
end architecture;
