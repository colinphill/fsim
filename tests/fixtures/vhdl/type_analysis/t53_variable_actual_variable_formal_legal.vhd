-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.2.2.2, 6.5.7.1: a variable is the actual of a formal
-- parameter of class variable, positionally and by name.
-- Expected: success.
-- fsim-standard: 2008
entity t53 is
end entity;
architecture a of t53 is
  procedure set_one(variable v : out integer) is
  begin
    v := 1;
  end procedure;
begin
  process
    variable x : integer;
  begin
    set_one(x);
    set_one(v => x);
    wait;
  end process;
end architecture;
