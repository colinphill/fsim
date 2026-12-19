-- fsim: top=bf_vhdl_protected_field_reads(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.6.2, 8.4 (selected names of indexed names): a method of a
-- protected object that reads one field of one element of its private array
-- of records gets that field's value only, whatever the other fields hold
-- and wherever the field lies in the record. fsim reads such a field
-- straight from the object's storage (closure audit item 1(c)); this checks
-- fields of 1, 10 (ascending), 13, 32 and 64 bits and one of 71, in arrays
-- indexed descending, ascending and from a nonzero bound, with 'U', 'X',
-- the weak values and '-' in the other fields and in the field read,
-- reads after writes of one field and of whole elements, and a record of
-- integers and booleans only.
library ieee;
use ieee.std_logic_1164.all;

package bf_vhdl_protected_field_reads_pkg is
  type elem_t is record
    flag : std_logic;
    asc  : std_logic_vector(0 to 9);
    id   : integer;
    wide : std_logic_vector(70 downto 0);
    w64  : std_logic_vector(63 downto 0);
    ok   : boolean;
    tag  : std_logic_vector(12 downto 0);
  end record;
  type nums_t is record
    a : integer;
    b : boolean;
    c : integer;
    d : integer range -5 to 5;
  end record;

  type down_store_t is protected
    procedure put(i : natural; e : elem_t);
    procedure set_tag(i : natural; v : std_logic_vector(12 downto 0));
    impure function flag_of(i : natural) return std_logic;
    impure function asc_of(i : natural) return std_logic_vector;
    impure function id_of(i : natural) return integer;
    impure function wide_of(i : natural) return std_logic_vector;
    impure function w64_of(i : natural) return std_logic_vector;
    impure function ok_of(i : natural) return boolean;
    impure function tag_of(i : natural) return std_logic_vector;
    impure function find_id(id : integer) return integer;
    impure function find_tag(v : std_logic_vector(12 downto 0)) return integer;
  end protected;

  type up_store_t is protected
    procedure put(i : natural; e : elem_t);
    impure function asc_of(i : natural) return std_logic_vector;
    impure function id_of(i : natural) return integer;
    impure function w64_of(i : natural) return std_logic_vector;
    impure function find_id(id : integer) return integer;
  end protected;

  type num_store_t is protected
    procedure put(i : natural; e : nums_t);
    procedure set_c(i : natural; v : integer);
    impure function b_of(i : natural) return boolean;
    impure function c_of(i : natural) return integer;
    impure function d_of(i : natural) return integer;
    impure function find_c(v : integer) return integer;
  end protected;
end package;

package body bf_vhdl_protected_field_reads_pkg is
  type down_store_t is protected body
    type arr_t is array (11 downto 0) of elem_t;
    variable q : arr_t;  -- every field starts 'U', integer'left or false
    procedure put(i : natural; e : elem_t) is
    begin
      q(i) := e;
    end procedure;
    procedure set_tag(i : natural; v : std_logic_vector(12 downto 0)) is
    begin
      q(i).tag := v;
    end procedure;
    impure function flag_of(i : natural) return std_logic is
    begin
      return q(i).flag;
    end function;
    impure function asc_of(i : natural) return std_logic_vector is
    begin
      return q(i).asc;
    end function;
    impure function id_of(i : natural) return integer is
    begin
      return q(i).id;
    end function;
    impure function wide_of(i : natural) return std_logic_vector is
    begin
      return q(i).wide;
    end function;
    impure function w64_of(i : natural) return std_logic_vector is
    begin
      return q(i).w64;
    end function;
    impure function ok_of(i : natural) return boolean is
    begin
      return q(i).ok;
    end function;
    impure function tag_of(i : natural) return std_logic_vector is
    begin
      return q(i).tag;
    end function;
    impure function find_id(id : integer) return integer is
    begin
      for i in q'range loop
        if q(i).id = id then
          return i;
        end if;
      end loop;
      return -1;
    end function;
    impure function find_tag(v : std_logic_vector(12 downto 0)) return integer is
    begin
      for i in q'range loop
        if q(i).tag = v then
          return i;
        end if;
      end loop;
      return -1;
    end function;
  end protected body;

  type up_store_t is protected body
    type arr_t is array (3 to 9) of elem_t;
    variable q : arr_t;
    procedure put(i : natural; e : elem_t) is
    begin
      q(i) := e;
    end procedure;
    impure function asc_of(i : natural) return std_logic_vector is
    begin
      return q(i).asc;
    end function;
    impure function id_of(i : natural) return integer is
    begin
      return q(i).id;
    end function;
    impure function w64_of(i : natural) return std_logic_vector is
    begin
      return q(i).w64;
    end function;
    impure function find_id(id : integer) return integer is
    begin
      for i in q'range loop
        if q(i).id = id then
          return i;
        end if;
      end loop;
      return -1;
    end function;
  end protected body;

  type num_store_t is protected body
    type arr_t is array (0 to 6) of nums_t;
    variable q : arr_t;
    procedure put(i : natural; e : nums_t) is
    begin
      q(i) := e;
    end procedure;
    procedure set_c(i : natural; v : integer) is
    begin
      q(i).c := v;
    end procedure;
    impure function b_of(i : natural) return boolean is
    begin
      return q(i).b;
    end function;
    impure function c_of(i : natural) return integer is
    begin
      return q(i).c;
    end function;
    impure function d_of(i : natural) return integer is
    begin
      return q(i).d;
    end function;
    impure function find_c(v : integer) return integer is
    begin
      for i in q'range loop
        if q(i).c = v then
          return i;
        end if;
      end loop;
      return -1;
    end function;
  end protected body;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_protected_field_reads_pkg.all;

entity bf_vhdl_protected_field_reads is
end entity;

architecture sim of bf_vhdl_protected_field_reads is
  shared variable down : down_store_t;
  shared variable up : up_store_t;
  shared variable nums : num_store_t;

  -- The value of element i's fields, every std_logic value somewhere.
  function v(i : natural; k : natural) return std_logic is
  begin
    return std_logic'val((i * 7 + k * 3) mod 9);
  end function;

  function make(i : natural) return elem_t is
    variable e : elem_t;
  begin
    e.flag := v(i, 0);
    for k in 0 to 9 loop
      e.asc(k) := v(i, k + 1);
    end loop;
    e.id := 1000 * i - 7;
    for k in 0 to 70 loop
      e.wide(k) := v(i, k + 11);
    end loop;
    for k in 0 to 63 loop
      e.w64(k) := v(i, k + 82);
    end loop;
    e.ok := i mod 3 = 1;
    for k in 0 to 12 loop
      e.tag(k) := v(i, k + 146);
    end loop;
    return e;
  end function;

  function img(s : std_logic_vector) return string is
    variable r : string(1 to s'length);
    variable n : positive := 1;
  begin
    for k in s'range loop
      r(n) := std_logic'image(s(k))(2);
      n := n + 1;
    end loop;
    return r;
  end function;
begin
  process
    variable e : elem_t;
    variable t : std_logic_vector(12 downto 0);
    variable n : integer := 0;
  begin
    -- Untouched elements: 'U' fields, integer'left, false.
    assert down.flag_of(4) = 'U' report "initial flag" severity failure;
    assert down.tag_of(11) = (12 downto 0 => 'U') report "initial tag" severity failure;
    assert down.id_of(0) = integer'left report "initial id" severity failure;
    assert not down.ok_of(7) report "initial ok" severity failure;
    assert down.find_tag((12 downto 0 => 'U')) = 11 report "find U tag" severity failure;
    assert up.find_id(integer'left) = 3 report "find initial id up" severity failure;
    for i in 0 to 11 loop
      down.put(i, make(i));
    end loop;
    for i in 3 to 9 loop
      up.put(i, make(i + 20));
    end loop;
    -- Every field of every element, many times over.
    for r in 1 to 200 loop
      for i in 0 to 11 loop
        e := make(i);
        assert down.flag_of(i) = e.flag report "flag " & integer'image(i) severity failure;
        assert down.asc_of(i) = e.asc
          report "asc " & integer'image(i) & " " & img(down.asc_of(i)) severity failure;
        assert down.id_of(i) = e.id report "id " & integer'image(i) severity failure;
        assert down.wide_of(i) = e.wide report "wide " & integer'image(i) severity failure;
        assert down.w64_of(i) = e.w64
          report "w64 " & integer'image(i) & " " & img(down.w64_of(i)) severity failure;
        assert down.ok_of(i) = e.ok report "ok " & integer'image(i) severity failure;
        assert down.tag_of(i) = e.tag
          report "tag " & integer'image(i) & " " & img(down.tag_of(i)) severity failure;
        n := n + down.find_id(1000 * i - 7) + down.find_tag(e.tag);
      end loop;
      for i in 3 to 9 loop
        e := make(i + 20);
        assert up.asc_of(i) = e.asc
          report "up asc " & integer'image(i) & " " & img(up.asc_of(i)) severity failure;
        assert up.id_of(i) = e.id report "up id " & integer'image(i) severity failure;
        assert up.w64_of(i) = e.w64 report "up w64 " & integer'image(i) severity failure;
        n := n + up.find_id(e.id);
      end loop;
    end loop;
    -- find_id gives i; find_tag the first (highest) index with that tag: the
    -- tags repeat every nine elements, so 0, 1 and 2 find 9, 10 and 11.
    assert n = 200 * (66 + 93 + 42) report "count " & integer'image(n) severity failure;
    -- One field rewritten, then read with the others unchanged.
    for i in 0 to 11 loop
      for k in 0 to 12 loop
        t(k) := std_logic'val((i + k) mod 9);
      end loop;
      down.set_tag(i, t);
      assert down.tag_of(i) = t report "set tag " & integer'image(i) severity failure;
      assert down.find_tag(t) >= i report "find set tag" severity failure;
      assert down.w64_of(i) = make(i).w64 report "kept w64" severity failure;
      assert down.id_of(i) = 1000 * i - 7 report "kept id" severity failure;
    end loop;
    -- Integers and booleans only.
    for i in 0 to 6 loop
      nums.put(i, (a => -i, b => i mod 2 = 0, c => i * i - 3, d => i - 3));
    end loop;
    for r in 1 to 300 loop
      for i in 0 to 6 loop
        assert nums.b_of(i) = (i mod 2 = 0) report "b" severity failure;
        assert nums.c_of(i) = i * i - 3 report "c" severity failure;
        assert nums.d_of(i) = i - 3 report "d" severity failure;
        assert nums.find_c(i * i - 3) = i report "find c" severity failure;
      end loop;
    end loop;
    nums.set_c(5, -100);
    assert nums.find_c(-100) = 5 report "find set c" severity failure;
    assert nums.d_of(5) = 2 report "kept d" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
