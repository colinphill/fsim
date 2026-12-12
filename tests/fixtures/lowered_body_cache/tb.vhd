-- SPDX-License-Identifier: Apache-2.0
use work.calc_pkg.all;

entity tb is
end entity;

architecture sim of tb is
begin
  process
    variable total : integer := 0;
  begin
    for i in 1 to 4 loop
      accumulate(total, i);
    end loop;
    report "RESULT total=" & integer'image(total) & " ticks="
      & integer'image(with_ticks(1));
    wait;
  end process;
end architecture;
