-- SPDX-License-Identifier: Apache-2.0
-- Lowered-body cache fixture (REPLAN R8, audit C2): the top path_pkg names.
use work.path_pkg.all;

entity tb_path is
end entity;

architecture sim of tb_path is
  signal probe : integer := 42;
begin
  process
    variable value : integer := 0;
  begin
    wait for 1 ns;
    read_probe(value);
    report "RESULT path=" & integer'image(value);
    wait;
  end process;
end architecture;
