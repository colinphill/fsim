-- fsim: top=bf_protected_wide_heap_records(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.4, 5.6.2, 9.3.7: a protected type's heap of records
-- wider than 64 bits holding nine-valued elements ('U' until written): a
-- linked list built, searched, updated in place and shrunk through access
-- values, in a protected type's methods and in a process's own variables. fsim holds such a heap as an associative array of wide elements
-- in the kernel (UVVM's scoreboard keeps its entries so).
-- Checked on nvc 1.23.1 and Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package bf_protected_wide_heap_records_pkg is
  type t_book is protected
    procedure add(constant tag : in natural; constant data : in std_logic_vector(99 downto 0));
    impure function find(constant tag : in natural) return std_logic_vector;
    procedure update(constant tag : in natural; constant bits : in std_logic_vector(3 downto 0));
    procedure remove(constant tag : in natural);
    impure function count return natural;
    impure function untouched_tail return std_logic;
  end protected;
end package;

package body bf_protected_wide_heap_records_pkg is
  type t_book is protected body
    type t_entry;
    type t_entry_ptr is access t_entry;
    type t_entry is record
      tag   : natural;
      data  : std_logic_vector(99 downto 0);
      spare : std_logic_vector(7 downto 0);
      link  : t_entry_ptr;
    end record;
    variable head : t_entry_ptr := null;

    procedure add(constant tag : in natural; constant data : in std_logic_vector(99 downto 0)) is
      variable e : t_entry_ptr;
    begin
      e := new t_entry;
      e.tag := tag;
      e.data := data;
      e.link := head;
      head := e;
    end procedure;

    impure function find(constant tag : in natural) return std_logic_vector is
      variable p : t_entry_ptr := head;
    begin
      while p /= null loop
        if p.tag = tag then
          return p.data;
        end if;
        p := p.link;
      end loop;
      return (99 downto 0 => 'X');
    end function;

    procedure update(constant tag : in natural; constant bits : in std_logic_vector(3 downto 0)) is
      variable p : t_entry_ptr := head;
    begin
      while p /= null loop
        if p.tag = tag then
          p.data(99 downto 96) := bits;
          return;
        end if;
        p := p.link;
      end loop;
    end procedure;

    procedure remove(constant tag : in natural) is
      variable p, prev : t_entry_ptr;
    begin
      p := head;
      prev := null;
      while p /= null loop
        if p.tag = tag then
          if prev = null then
            head := p.link;
          else
            prev.link := p.link;
          end if;
          deallocate(p);
          return;
        end if;
        prev := p;
        p := p.link;
      end loop;
    end procedure;

    impure function count return natural is
      variable p : t_entry_ptr := head;
      variable n : natural := 0;
    begin
      while p /= null loop
        n := n + 1;
        p := p.link;
      end loop;
      return n;
    end function;

    -- The spare field is never written: 'U' (the nine-valued initial value).
    impure function untouched_tail return std_logic is
    begin
      if head = null then
        return '-';
      end if;
      return head.spare(0);
    end function;
  end protected body;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_protected_wide_heap_records_pkg.all;

entity bf_protected_wide_heap_records is
end entity;

architecture test of bf_protected_wide_heap_records is
  shared variable book : t_book;
  signal protected_done : boolean := false;
begin
  process
    variable v : std_logic_vector(99 downto 0);
  begin
    for i in 1 to 50 loop
      v := std_logic_vector(to_unsigned(i * 3, 100));
      v(70) := 'H';
      book.add(i, v);
    end loop;
    assert book.count = 50 report "FAIL count " & integer'image(book.count) severity failure;
    v := book.find(17);
    assert v(70) = 'H' report "FAIL weak bit kept" severity failure;
    assert to_integer(unsigned(v(7 downto 0))) = 51 report "FAIL value 17" severity failure;
    book.update(17, "1010");
    v := book.find(17);
    assert v(99 downto 96) = "1010" report "FAIL update" severity failure;
    for i in 1 to 50 loop
      if i mod 3 = 0 then
        book.remove(i);
      end if;
    end loop;
    assert book.count = 34 report "FAIL count after remove " & integer'image(book.count)
      severity failure;
    v := book.find(18);
    assert v(0) = 'X' report "FAIL removed entry found" severity failure;
    v := book.find(49);
    assert to_integer(unsigned(v(7 downto 0))) = 147 report "FAIL value 49" severity failure;
    assert book.untouched_tail = 'U' report "FAIL spare not U" severity failure;
    protected_done <= true;
    wait;
  end process;

  -- The same list held by a process's own access variables (its heap).
  local : process
    type t_node;
    type t_node_ptr is access t_node;
    type t_node is record
      tag   : natural;
      data  : std_logic_vector(99 downto 0);
      spare : std_logic_vector(7 downto 0);
      link  : t_node_ptr;
    end record;
    variable head, p, prev : t_node_ptr;
    variable n : natural;
    variable v : std_logic_vector(99 downto 0);
  begin
    for i in 1 to 40 loop
      p := new t_node;
      p.tag := i;
      v := std_logic_vector(to_unsigned(i * 5, 100));
      v(80) := 'L';
      p.data := v;
      p.link := head;
      head := p;
    end loop;
    -- Remove every fourth node.
    p := head;
    prev := null;
    while p /= null loop
      if p.tag mod 4 = 0 then
        if prev = null then
          head := p.link;
        else
          prev.link := p.link;
        end if;
        deallocate(p);
        if prev = null then
          p := head;
        else
          p := prev.link;
        end if;
      else
        prev := p;
        p := p.link;
      end if;
    end loop;
    n := 0;
    p := head;
    while p /= null loop
      n := n + 1;
      assert p.tag mod 4 /= 0 report "FAIL removed node kept" severity failure;
      assert to_integer(unsigned(p.data(15 downto 0))) = p.tag * 5
        report "FAIL node value " & integer'image(p.tag) severity failure;
      assert p.data(80) = 'L' report "FAIL weak bit kept" severity failure;
      assert p.spare(3) = 'U' report "FAIL spare not U" severity failure;
      p := p.link;
    end loop;
    assert n = 30 report "FAIL local count " & integer'image(n) severity failure;
    if not protected_done then
      wait until protected_done;
    end if;
    report "PASS";
    wait;
  end process;
end architecture;
