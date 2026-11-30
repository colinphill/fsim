-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 19.4.3, 19.8, 15.4.3: the selected names of a record
-- object (vhpiSelectedNames) are one per element; for the elements f and
-- \F\ (f : integer, \F\ : a 5-element std_logic_vector) the CaseName
-- property is "s.f" and "s.\F\" (the extended identifier as written,
-- backslashes included), and each handle reads its own element's value.
-- Expected values from the LRM; not verified on a commercial simulator.
library ieee;
use ieee.std_logic_1164.all;

entity top is
end entity;

architecture rtl of top is
  type rec_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
  end record;
  signal s : rec_t := (f => 7, \F\ => "10011");
  constant c : rec_t := (\F\ => "01100", f => 12);
begin
  main : process
  begin
    wait;
  end process;
end architecture;
