-- fsim: top=bf_vhdl_record_nine_valued_default(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.3, 5.6.2: a variable without an initial value has
-- its type's default: each record element its own (an integer's left bound,
-- a STD_ULOGIC vector's 'U' elements, a STRING's NULs, a BOOLEAN's FALSE),
-- also in an array of records, a nested record and a protected type's
-- private variable.
library ieee;
use ieee.std_logic_1164.all;

package bf_vhdl_record_nine_valued_default_pkg is
  type elem_t is record
    n    : natural;
    name : string(1 to 2);
    data : std_logic_vector(3 downto 0);
    bit1 : std_logic;
    ok   : boolean;
    i    : integer range -5 to 5;
  end record;
  type elem_arr is array (0 to 2) of elem_t;
  type outer_t is record
    inner : elem_t;
    count : integer range 3 to 9;
  end record;
  type store_t is protected
    procedure put(index : natural; value : elem_t);
    impure function get(index : natural) return elem_t;
  end protected;
end package;

package body bf_vhdl_record_nine_valued_default_pkg is
  type store_t is protected body
    variable items : elem_arr;
    procedure put(index : natural; value : elem_t) is
    begin
      items(index) := value;
    end procedure;
    impure function get(index : natural) return elem_t is
    begin
      return items(index);
    end function;
  end protected body;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_record_nine_valued_default_pkg.all;

entity bf_vhdl_record_nine_valued_default is
end entity;

architecture sim of bf_vhdl_record_nine_valued_default is
  shared variable store : store_t;

  procedure check_default(e : elem_t; label_text : string) is
  begin
    assert e.n = 0 report label_text & ".n" severity failure;
    assert e.name = (1 to 2 => nul) report label_text & ".name" severity failure;
    assert e.data = "UUUU" report label_text & ".data" severity failure;
    assert e.bit1 = 'U' report label_text & ".bit1" severity failure;
    assert not e.ok report label_text & ".ok" severity failure;
    assert e.i = -5 report label_text & ".i" severity failure;
  end procedure;
begin
  process
    variable arr : elem_arr;
    variable one : elem_t;
    variable outer : outer_t;
    variable e : elem_t;
  begin
    check_default(arr(2), "arr(2)");
    check_default(one, "one");
    check_default(outer.inner, "outer.inner");
    assert outer.count = 3 report "outer.count" severity failure;
    check_default(store.get(1), "store.get(1)");
    e.n := 7;
    e.data := x"A";
    store.put(1, e);
    e := store.get(1);
    assert e.n = 7 and e.data = x"A" and e.bit1 = 'U' report "store round trip" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
