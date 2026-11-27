-- SPDX-License-Identifier: Apache-2.0
-- An attribute specification may name a subprogram through an alias of it
-- (IEEE 1076-2019 7.2: "An attribute specification may reference a named
-- entity by using an alias for that entity in the entity name list"); the
-- specification then decorates the subprogram the alias denotes, declared
-- in the package, so FOREIGN makes that subprogram foreign (20.2.4): the
-- body completing it in the package body is never executed, and a call by
-- either name runs the execution function (14.4.1, 20.4.2).
package direct_alias is
  function seven (n : integer) return integer;
end package;

package body direct_alias is
  function seven (n : integer) return integer is
  begin
    return 1000;
  end function;
end package body;

entity foreign_inv is
  port (a : in bit; y : out bit);
end entity;

architecture model of foreign_inv is
  attribute foreign of model : architecture is
    "VHPIDIRECT null direct_elab direct_exec";
begin
end architecture;

entity top is
end entity;

architecture t of top is
  alias lucky is work.direct_alias.seven [integer return integer];
  attribute foreign of lucky : function is
    "VHPIDIRECT fsim_foreign_vhpi_direct_plugin direct_seven";
  signal a, y : bit;
  signal r : integer := 0;
begin
  u1 : entity work.foreign_inv port map (a => a, y => y);
  main : process
  begin
    wait for 1 ns;
    -- 7 + 7
    r <= lucky(1) + work.direct_alias.seven(2);
    wait;
  end process;
end architecture;
