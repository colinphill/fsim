-- fsim: top=bf_vhdl_protected_nine_valued_elements(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.6.2, 16.7 (std_logic_1164): a protected object's private
-- array of records with std_logic fields keeps all nine values of every
-- element. Its methods read one field of one element, replace one element,
-- and return one element; fsim reads and writes such fields in place in the
-- object's storage (closure audit item 1; the types are a package's, as
-- UVVM's queues are), which must keep 'U', the weak values and '-' exactly
-- as a copy of the whole array would. A process's own array of the
-- records, written one whole element at a time, keeps them too.
library ieee;
use ieee.std_logic_1164.all;

package bf_vhdl_protected_nine_valued_elements_pkg is
  type elem_t is record
    id   : natural;
    data : std_logic_vector(7 downto 0);
    flag : std_logic;
    tag  : std_logic_vector(39 downto 0);  -- a record wider than 64 bits
  end record;

  type store_t is protected
    procedure put(i : natural; e : elem_t);
    procedure set_bit(i : natural; b : natural; v : std_logic);
    impure function get(i : natural) return elem_t;
    impure function bit_of(i : natural; b : natural) return std_logic;
    impure function flag_of(i : natural) return std_logic;
    impure function find(id : natural) return integer;
  end protected;
end package;

package body bf_vhdl_protected_nine_valued_elements_pkg is
  type store_t is protected body
    type arr_t is array (0 to 15) of elem_t;
    variable q : arr_t;  -- every element starts with 'U' fields
    procedure put(i : natural; e : elem_t) is
    begin
      q(i) := e;
    end procedure;
    procedure set_bit(i : natural; b : natural; v : std_logic) is
    begin
      q(i).data(b) := v;
    end procedure;
    impure function get(i : natural) return elem_t is
    begin
      return q(i);
    end function;
    impure function bit_of(i : natural; b : natural) return std_logic is
    begin
      return q(i).data(b);
    end function;
    impure function flag_of(i : natural) return std_logic is
    begin
      return q(i).flag;
    end function;
    impure function find(id : natural) return integer is
    begin
      for i in q'range loop
        if q(i).id = id then
          return i;
        end if;
      end loop;
      return -1;
    end function;
  end protected body;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_protected_nine_valued_elements_pkg.all;

entity bf_vhdl_protected_nine_valued_elements is
end entity;

architecture sim of bf_vhdl_protected_nine_valued_elements is
  shared variable s : store_t;
begin
  process
    variable e : elem_t;
    variable n : integer := 0;
    type local_t is array (0 to 9) of elem_t;
    variable local : local_t;
    constant init : std_logic_vector(7 downto 0) := "UX01ZWLH";
  begin
    -- Untouched elements read 'U'.
    assert s.bit_of(3, 5) = 'U' report "initial bit not U" severity failure;
    assert s.flag_of(9) = 'U' report "initial flag not U" severity failure;
    -- Whole elements with every value.
    for i in 0 to 15 loop
      e.id := 100 + i;
      e.data := init;
      e.data(i mod 8) := '-';
      e.flag := 'H' when i mod 2 = 0 else 'W';
      e.tag := (others => std_logic'val(i mod 9));
      e.tag(i) := 'Z';
      s.put(i, e);
    end loop;
    -- One bit at a time, many times over.
    for k in 1 to 2000 loop
      s.set_bit(k mod 16, k mod 8, std_logic'val(k mod 9));
      if s.bit_of(k mod 16, k mod 8) = std_logic'val(k mod 9) then
        n := n + 1;
      end if;
      n := n + s.find(100 + k mod 16);
    end loop;
    -- Each read after a write sees the written value; find gives k mod 16.
    assert n = 17000 report "count " & integer'image(n) severity failure;
    e := s.get(5);
    assert e.id = 105 report "get id" severity failure;
    assert e.flag = 'W' report "get flag " & std_logic'image(e.flag) severity failure;
    for b in 0 to 39 loop
      if b = 5 then
        assert e.tag(b) = 'Z' report "get tag bit 5" severity failure;
      else
        assert e.tag(b) = std_logic'val(5)
          report "get tag bit " & integer'image(b) & " is " & std_logic'image(e.tag(b))
          severity failure;
      end if;
    end loop;
    assert s.flag_of(4) = 'H' report "flag H" severity failure;
    -- Element i: only bit i mod 8 was rewritten, last by the largest
    -- k <= 2000 with k mod 16 = i; the other bits keep the put values.
    for i in 0 to 15 loop
      e := s.get(i);
      for b in 0 to 7 loop
        if b = i mod 8 then
          assert e.data(b) = std_logic'val((2000 - (2000 - i) mod 16) mod 9)
            report "element " & integer'image(i) & " bit " & integer'image(b) & " is "
              & std_logic'image(e.data(b)) severity failure;
        else
          assert e.data(b) = init(b)
            report "element " & integer'image(i) & " kept bit " & integer'image(b) & " is "
              & std_logic'image(e.data(b)) severity failure;
        end if;
      end loop;
    end loop;
    -- A local array of records, whole elements written by index.
    for k in 0 to 99 loop
      e.id := k;
      e.data := init;
      e.data(k mod 8) := std_logic'val(k mod 9);
      e.flag := std_logic'val((k + 4) mod 9);
      e.tag := (others => std_logic'val((k + 1) mod 9));
      local(k mod 10) := e;
    end loop;
    for i in 0 to 9 loop
      -- Element i last took k = 90 + i.
      assert local(i).id = 90 + i report "local id" severity failure;
      assert local(i).flag = std_logic'val((94 + i) mod 9) report "local flag" severity failure;
      assert local(i).tag = (39 downto 0 => std_logic'val((91 + i) mod 9))
        report "local tag" severity failure;
      for b in 0 to 7 loop
        if b = (90 + i) mod 8 then
          assert local(i).data(b) = std_logic'val((90 + i) mod 9)
            report "local written bit" severity failure;
        else
          assert local(i).data(b) = init(b) report "local kept bit" severity failure;
        end if;
      end loop;
    end loop;
    s.set_bit(2, 0, 'U');
    assert s.get(2).data(0) = 'U' report "U written back" severity failure;
    s.set_bit(2, 1, 'L');
    assert s.get(2).data(1) = 'L' report "L written back" severity failure;
    assert s.bit_of(2, 1) = 'L' report "L read back" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
