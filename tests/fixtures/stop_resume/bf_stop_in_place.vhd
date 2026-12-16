-- SPDX-License-Identifier: Apache-2.0
-- STOP inside a protected method between two field writes of one element
-- of its private array of records (IEEE 1076-2008 16.5): when the run
-- continues, the method goes on after the STOP with the field value the
-- first write left, and every call agrees with a plain model in the
-- process. (The kernel writes such fields in the object in place; the STOP
-- hands the method over with its private array taken from the object.)
use std.env.all;

package bf_stop_in_place_pkg is
  type rec is record
    name  : string(1 to 4);
    count : integer;
  end record;
  type recs is array (0 to 15) of rec;
  type store is protected
    procedure bump(i : natural; v : integer; halt : boolean);
    impure function count(i : natural) return integer;
  end protected;
end package;

package body bf_stop_in_place_pkg is
  type store is protected body
    variable items : recs := (others => (name => "....", count => 0));
    procedure bump(i : natural; v : integer; halt : boolean) is
    begin
      items(i).count := items(i).count + v;
      if halt then
        stop;
      end if;
      items(i).count := items(i).count * 2;
    end procedure;
    impure function count(i : natural) return integer is
    begin
      return items(i).count;
    end function;
  end protected body;
end package body;

use work.bf_stop_in_place_pkg.all;

package bf_stop_in_place_object is
  shared variable s : store;
end package;

use work.bf_stop_in_place_pkg.all;
use work.bf_stop_in_place_object.all;

entity bf_stop_in_place is
  generic (STOP_AT : integer := 150);
end entity;

architecture sim of bf_stop_in_place is
begin
  process
    variable model : integer_vector(0 to 15) := (others => 0);
    variable bad   : natural := 0;
    variable i     : natural;
  begin
    for k in 1 to 200 loop
      i := k mod 16;
      s.bump(i, k, k = STOP_AT);
      model(i) := (model(i) + k) * 2;
      if s.count(i) /= model(i) then
        bad := bad + 1;
      end if;
    end loop;
    if bad = 0 then
      report "PASS";
    else
      report "FAIL mismatches=" & integer'image(bad) severity error;
    end if;
    wait;
  end process;
end architecture;
