-- SPDX-License-Identifier: Apache-2.0
-- Lowered-body cache fixture (REPLAN R8, audit F1): a second top, analyzed
-- as VHDL-2019 (its design's INTEGER is 64 bits, IEEE 1076-2019 5.2.3.1),
-- calling the package's subprograms from a process of its own. What tb
-- filled must not be replayed into it.
use work.calc_pkg.all;

entity tb_wide is
end entity;

architecture sim of tb_wide is
begin
  other : process
    variable total : integer := 0;
  begin
    accumulate(total, 5);
    report "RESULT wide total=" & integer'image(total) & " pair="
      & integer'image(pair_sum(2));
    wait;
  end process;
end architecture;
