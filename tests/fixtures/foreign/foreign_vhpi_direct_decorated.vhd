-- SPDX-License-Identifier: Apache-2.0
-- A subprogram is foreign exactly when an attribute specification of
-- STD.STANDARD's FOREIGN decorates its declaration (IEEE 1076-2019 7.2,
-- 16.3, 20.2.4): the body completing a foreign declaration of a package is
-- never executed, and the call runs the execution function (14.4.1,
-- 20.4.2). Of the overloaded seven, the signature names only the INTEGER
-- one, so seven('1') runs its body; the extended identifier \Ext Seven\
-- designates only the function declared with that identifier. An `all`
-- specification decorates the architecture it is written in.
package direct_decorated is
  function seven (n : integer) return integer;
  function seven (b : bit) return integer;
  attribute foreign of seven [integer return integer] : function is
    "VHPIDIRECT fsim_foreign_vhpi_direct_plugin direct_seven";
  function \Ext Seven\ (n : integer) return integer;
  function ext_seven (n : integer) return integer;
  attribute foreign of \Ext Seven\ : function is
    "VHPIDIRECT fsim_foreign_vhpi_direct_plugin direct_seven";
end package;

package body direct_decorated is
  function seven (n : integer) return integer is
  begin
    return 0;
  end function;
  function seven (b : bit) return integer is
  begin
    return 100;
  end function;
  function \Ext Seven\ (n : integer) return integer is
  begin
    return 0;
  end function;
  function ext_seven (n : integer) return integer is
  begin
    return 1000;
  end function;
end package body;

entity foreign_inv is
  port (a : in bit; y : out bit);
end entity;

architecture model of foreign_inv is
  attribute foreign of all : architecture is
    "VHPIDIRECT null direct_elab direct_exec";
begin
end architecture;

use work.direct_decorated.all;

entity top is
end entity;

architecture t of top is
  signal a, y : bit;
  signal r : integer := 0;
begin
  u1 : entity work.foreign_inv port map (a => a, y => y);
  main : process
  begin
    wait for 1 ns;
    -- 7 + 100 + 7 + 1000
    r <= seven(2) + seven('1') + \Ext Seven\(3) + ext_seven(4);
    wait;
  end process;
end architecture;
