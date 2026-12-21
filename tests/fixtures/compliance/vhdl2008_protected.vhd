-- fsim: top=process_use_std_textio_batch56(sim) top=bf_protected_nested_heap_updates(test) top=bf_protected_nine_values(test) top=bf_protected_wide_heap_records(test) top=bf_vhdl_protected_field_reads(sim) top=bf_vhdl_protected_formal_heaps top=bf_vhdl_protected_method_caller_heap(sim) top=bf_vhdl_protected_method_invoker_only_heap(sim) top=bf_vhdl_protected_method_reentry_heap(sim) top=bf_vhdl_protected_narrow_nine_valued(sim) top=bf_vhdl_protected_nine_valued_elements(sim) top=bf_vhdl_protected_nine_valued_fields(sim) top=bf_vhdl_protected_private_line(sim) top=bf_vhdl_protected_recursive_member_write(a) top=vhdl_protected_method_alias(a) top=m44_psl_scalar_conditions(a) top=q02b_type_mark(t) top=bf_vhdl_qualified_literal_concatenation_constant_slices(sim) top=bf_vhdl_qualified_runtime_slice_actual(sim) top=bf_vhdl_qualified_runtime_slice_relations(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vhdl_process_use_std_textio_batch56 ====
-- IEEE 1076-2008 12.4: a process-local use clause makes std.textio visible.
entity process_use_std_textio_batch56 is
end entity;

architecture sim of process_use_std_textio_batch56 is
begin
  writer : process
    use std.textio;
    variable line_buffer : textio.line;
  begin
    textio.write(line_buffer, string'("PASS"));
    textio.writeline(textio.output, line_buffer);
    wait;
  end process;
end architecture;


-- ==== bf_protected_nested_heap_updates ====
-- IEEE 1076-2008 5.6.2, 4.2.2.1, 9.3.7: a protected type's variables,
-- including the heap its access values designate, are one object: a
-- method that calls another method of the same object sees and keeps that
-- call's updates (allocations, the count, an array element), and its own
-- later updates keep them too. fsim loads a protected method's heap tables
-- and variables per call; a private copy written back whole would drop a
-- nested call's updates, and copying the growing heap tables per call made
-- UVVM's scoreboard quadratic.
-- Checked on nvc 1.23.1 and Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;

package bf_protected_nested_heap_updates_pkg is
  type t_store is protected
    procedure add(constant v : in integer);
    procedure add_nested(constant v : in integer);
    procedure drop_first;
    impure function count return natural;
    impure function sum return integer;
    impure function history(constant i : in natural) return integer;
  end protected;
end package;

package body bf_protected_nested_heap_updates_pkg is
  type t_store is protected body
    type t_node;
    type t_node_ptr is access t_node;
    type t_node is record
      val  : integer;
      link : t_node_ptr;
    end record;
    variable head : t_node_ptr := null;
    variable n    : natural := 0;
    variable hist : integer_vector(0 to 7) := (others => 0);

    procedure add(constant v : in integer) is
    begin
      head := new t_node'(v, head);
      n := n + 1;
      hist(n mod 8) := v;
    end procedure;

    procedure add_nested(constant v : in integer) is
      variable mine : t_node_ptr;
    begin
      -- Allocated before the nested calls, linked after them.
      mine := new t_node'(v * 10, null);
      add(v);
      hist(0) := hist(0) + 100;
      mine.link := head;
      head := mine;
      n := n + 1;
      add(v + 1);
    end procedure;

    procedure drop_first is
      variable old : t_node_ptr;
    begin
      if head /= null then
        old := head;
        head := head.link;
        deallocate(old);
        n := n - 1;
      end if;
    end procedure;

    impure function count return natural is
      variable p : t_node_ptr := head;
      variable c : natural := 0;
    begin
      while p /= null loop
        c := c + 1;
        p := p.link;
      end loop;
      assert c = n report "FAIL list length " & integer'image(c)
        & " /= count " & integer'image(n) severity failure;
      return c;
    end function;

    impure function sum return integer is
      variable p : t_node_ptr := head;
      variable s : integer := 0;
    begin
      while p /= null loop
        s := s + p.val;
        p := p.link;
      end loop;
      return s;
    end function;

    impure function history(constant i : in natural) return integer is
    begin
      return hist(i);
    end function;
  end protected body;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_protected_nested_heap_updates_pkg.all;

entity bf_protected_nested_heap_updates is
end entity;

architecture test of bf_protected_nested_heap_updates is
  shared variable store : t_store;
begin
  process
  begin
    store.add(1);
    store.add_nested(5);
    -- 1, then 5, 50 and 6.
    assert store.count = 4 report "FAIL count " & integer'image(store.count)
      severity failure;
    assert store.sum = 62 report "FAIL sum " & integer'image(store.sum)
      severity failure;
    -- hist(1) = 1, hist(2) = 5 (nested), hist(0) = 100, hist(4) = 6.
    assert store.history(1) = 1 and store.history(2) = 5
      and store.history(0) = 100 and store.history(4) = 6
      report "FAIL history" severity failure;
    for i in 1 to 200 loop
      store.add_nested(i);
    end loop;
    assert store.count = 604 report "FAIL count after loop "
      & integer'image(store.count) severity failure;
    store.drop_first;
    store.drop_first;
    assert store.count = 602 report "FAIL count after drop "
      & integer'image(store.count) severity failure;
    -- Each add_nested(i) adds i + 10 i + (i + 1) = 12 i + 1; the last two
    -- nodes added (201, then 2000) are dropped.
    assert store.sum = 62 + 12 * 20100 + 200 - 201 - 2000
      report "FAIL sum after loop " & integer'image(store.sum) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_protected_nine_values ====
-- IEEE 1076-2019 5.6.2, 16.7: a protected type's private variables of
-- std_ulogic-based types keep all nine values: 'U' until written (their
-- initial values), and 'W', 'L', 'H', '-' as written, in a scalar, a
-- vector, an array of vectors and a wide array. fsim stored them as their
-- Logic4 projection ('U' read 'X', 'L' and 'H' read '0' and '1'). (Each
-- member has an explicit 'U' initial value: a std_ulogic-based private
-- variable without one is still refused, KF-1215-4.)
-- Checked on nvc 1.23.1 and Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;

package bf_protected_nine_values_pkg is
  type t_rows is array (0 to 1) of std_logic_vector(3 downto 0);
  type t_wide is array (0 to 1) of std_logic_vector(129 downto 0);
  type t_store is protected
    impure function scalar return std_logic;
    impure function vector return std_logic_vector;
    impure function row(constant i : in natural) return std_logic_vector;
    impure function wide(constant i : in natural) return std_logic_vector;
    procedure set_scalar(constant v : in std_logic);
    procedure set_vector(constant x : in std_logic_vector(3 downto 0));
    procedure set_row(constant i : in natural; constant v : in std_logic_vector(3 downto 0));
    procedure set_wide(constant i : in natural; constant v : in std_logic_vector(129 downto 0));
  end protected;
end package;

package body bf_protected_nine_values_pkg is
  type t_store is protected body
    variable s : std_logic := 'U';
    variable v : std_logic_vector(3 downto 0) := (others => 'U');
    variable r : t_rows := (others => (others => 'U'));
    variable w : t_wide := (others => (others => 'U'));
    impure function scalar return std_logic is begin return s; end function;
    impure function vector return std_logic_vector is begin return v; end function;
    impure function row(constant i : in natural) return std_logic_vector is
    begin
      return r(i);
    end function;
    impure function wide(constant i : in natural) return std_logic_vector is
    begin
      return w(i);
    end function;
    procedure set_scalar(constant v : in std_logic) is begin s := v; end procedure;
    procedure set_vector(constant x : in std_logic_vector(3 downto 0)) is
    begin
      v := x;
    end procedure;
    procedure set_row(constant i : in natural; constant v : in std_logic_vector(3 downto 0)) is
    begin
      r(i) := v;
    end procedure;
    procedure set_wide(constant i : in natural; constant v : in std_logic_vector(129 downto 0)) is
    begin
      w(i) := v;
    end procedure;
  end protected body;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_protected_nine_values_pkg.all;

entity bf_protected_nine_values is
end entity;

architecture test of bf_protected_nine_values is
  shared variable store : t_store;
begin
  process
    variable wide_value : std_logic_vector(129 downto 0);
  begin
    -- Initial values: 'U' (std_ulogic'LEFT) everywhere.
    assert store.scalar = 'U' report "FAIL scalar initial" severity failure;
    assert store.vector = "UUUU" report "FAIL vector initial" severity failure;
    assert store.row(1) = "UUUU" report "FAIL row initial" severity failure;
    assert store.wide(0)(129 downto 126) = "UUUU" report "FAIL wide initial" severity failure;
    store.set_scalar('H');
    assert store.scalar = 'H' report "FAIL scalar H" severity failure;
    store.set_scalar('L');
    assert store.scalar = 'L' report "FAIL scalar L" severity failure;
    store.set_vector("WLH-");
    assert store.vector = "WLH-" report "FAIL vector" severity failure;
    store.set_row(1, "U-WL");
    assert store.row(1) = "U-WL" and store.row(0) = "UUUU" report "FAIL row" severity failure;
    wide_value := (others => '0');
    wide_value(129 downto 120) := "UX01ZWLH-U";
    wide_value(3 downto 0) := "HLW-";
    store.set_wide(1, wide_value);
    assert store.wide(1) = wide_value report "FAIL wide" severity failure;
    assert store.wide(0)(5 downto 0) = "UUUUUU" report "FAIL wide other row" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_protected_wide_heap_records ====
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


-- ==== bf_vhdl_protected_field_reads ====
-- Also run alone (top bf_vhdl_protected_field_reads) by a kernel fast-path test in tests/fixtures/vhdl/; its counters
-- are this design's: keep it a top of its own here.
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


-- ==== bf_vhdl_protected_formal_heaps ====
-- A method with protected-type formals allocates objects (IEEE 1076-2008 4.2.2.1,
-- 5.6.2, 8.4): each `new` gives an access value of its own, whichever way the
-- method's activation runs, and an array of arrays' row slices do not change it.
library ieee;
use ieee.std_logic_1164.all;
package bf_vhdl_protected_formal_heaps_pkg is
  type item is record v : integer; w : integer_vector(0 to 3); end record;
  type items is array (natural range <>) of item;
  function one(v : integer) return items;
  type node; type ptr is access node;
  type node is record v : integer; s : std_logic; nx : ptr; end record;
  type list_t is protected
    procedure add(x : items; name : string := "");
    procedure join(variable l1, l2 : inout list_t);
    impure function value_at(k : integer) return integer;
    impure function total return integer;
    impure function count return integer;
  end protected;
end;
package body bf_vhdl_protected_formal_heaps_pkg is
  function one(v : integer) return items is
    variable r : items(0 to 0);
  begin
    r(0).v := v;
    return r;
  end;
  type list_t is protected body
    variable head : ptr;
    variable n : integer := 0;
    procedure add(x : items; name : string := "") is
      variable a, b : ptr;
    begin
      a := new node'(x(x'low).v, '0', null);
      b := new node'(x(x'low).v + 100, '1', null);
      a.nx := b;
      b.nx := head;
      head := a;
      n := n + 2;
    end;
    impure function value_at(k : integer) return integer is
      variable p : ptr := head;
    begin
      for i in 1 to k loop p := p.nx; end loop;
      return p.v;
    end;
    procedure join(variable l1, l2 : inout list_t) is
      variable a, b : ptr;
    begin
      a := new node'(l1.value_at(0), '0', null);
      b := new node'(l2.value_at(0), '1', null);
      a.nx := b;
      b.nx := head;
      head := a;
      n := n + 2;
    end;
    impure function total return integer is
      variable p : ptr := head; variable t : integer := 0;
    begin
      while p /= null loop t := t + p.v; p := p.nx; end loop;
      return t;
    end;
    impure function count return integer is
      variable p : ptr := head; variable t : integer := 0;
    begin
      while p /= null and t < 100 loop t := t + 1; p := p.nx; end loop;
      return t;
    end;
  end protected body;
end;
use work.bf_vhdl_protected_formal_heaps_pkg.all;
entity bf_vhdl_protected_formal_heaps is end;
architecture t of bf_vhdl_protected_formal_heaps is
  shared variable l, m, x : list_t;
begin
  process
    type rows is array (natural range <>) of integer_vector;
    variable t : integer := 0;
    procedure check(a : rows; r : out integer) is
      variable n, s : integer := 0;
    begin
      for i in 0 to a'length - 1 loop
        n := 0;
        for j in 0 to a(i)'length - 1 loop
          n := n + 1;
          s := s + a(i)(j) * n;
        end loop;
      end loop;
      r := s;
    end;
    procedure sum(x, y : integer_vector; r : out integer) is
      variable v : rows(0 to 1)(0 to maximum(x'length, y'length) - 1)
        := (others => (others => 0));
    begin
      v(0)(0 to x'length - 1) := x;
      v(1)(0 to y'length - 1) := y;
      check(v, r);
    end;
  begin
    sum((0 => 100), (12, 14, 16), t);
    assert t = 188 report "sum " & integer'image(t) severity error;
    l.add(one(1)); l.add(one(2)); l.add(one(3));
    assert l.count = 6 report "count " & integer'image(l.count) severity error;
    assert l.total = 312 report "total " & integer'image(l.total) severity error;
    m.add(one(7));
    x.join(l, m);
    x.join(m, l);
    assert x.count = 4 report "joined count " & integer'image(x.count) severity error;
    assert x.total = 20 report "joined total " & integer'image(x.total) severity error;
    report "PASS";
    wait;
  end process;
end;


-- ==== bf_vhdl_protected_method_caller_heap ====
-- IEEE 1076-2008 5.4.1, 5.6.2: an access type's objects form one
-- collection. A plain procedure called from a protected method allocates
-- and deallocates objects of a package access type through the method's
-- private variable (and writes a local LINE); the process allocates
-- objects of the same type itself, between method calls on two objects.
-- Every object stays designated by the variable that holds it.
use std.textio.all;

package bf_vhdl_protected_method_caller_heap_pkg is
  type iarr is array (natural range <>) of integer;
  type iarr_ptr is access iarr;
  procedure grow(variable a : inout iarr_ptr; n : integer);
  procedure note(variable l : inout line; n : integer);
  type acc_t is protected
    procedure add(n : integer);
    impure function sum return integer;
    impure function count return natural;
  end protected;
end package;

package body bf_vhdl_protected_method_caller_heap_pkg is
  procedure grow(variable a : inout iarr_ptr; n : integer) is
    variable t : iarr_ptr;
  begin
    if a = null then
      a := new iarr'(0 => n);
      return;
    end if;
    t := new iarr(0 to a'length);
    t(0 to a'length - 1) := a.all;
    t(a'length) := n;
    deallocate(a);
    a := t;
  end procedure;

  procedure note(variable l : inout line; n : integer) is
  begin
    write(l, n);
    write(l, string'(","));
  end procedure;

  type acc_t is protected body
    variable pa : iarr_ptr;
    variable text_len : natural := 0;
    procedure add(n : integer) is
      variable l : line;
    begin
      note(l, n);
      text_len := text_len + l'length;
      deallocate(l);
      grow(pa, n);
    end procedure;
    impure function sum return integer is
      variable s : integer := 0;
    begin
      for i in pa'range loop
        s := s + pa(i);
      end loop;
      return s;
    end function;
    impure function count return natural is
    begin
      return pa'length + 1000 * text_len;
    end function;
  end protected body;
end package body;

use work.bf_vhdl_protected_method_caller_heap_pkg.all;

entity bf_vhdl_protected_method_caller_heap is
end entity;

architecture sim of bf_vhdl_protected_method_caller_heap is
  shared variable first : acc_t;
  shared variable second : acc_t;
begin
  process
    variable mine : iarr_ptr;
  begin
    mine := new iarr'(7, 8, 9);
    grow(mine, 10);
    for i in 1 to 4 loop
      first.add(i);
      grow(mine, i);
      second.add(10 * i);
      wait for 1 ns;
    end loop;
    assert first.sum = 10 and first.count = 4 + 1000 * 8
      report "first: sum " & integer'image(first.sum) & " count " & integer'image(first.count)
      severity failure;
    assert second.sum = 100 and second.count = 4 + 1000 * 12
      report "second: sum " & integer'image(second.sum) & " count " & integer'image(second.count)
      severity failure;
    assert mine'length = 8 and mine(1) = 8 and mine(3) = 10 and mine(7) = 4
      report "process heap: length " & integer'image(mine'length)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_protected_method_invoker_only_heap ====
-- IEEE 1076-2008 5.4.1: an access type's objects form one collection. A
-- protected method calls a package procedure that allocates and frees an
-- object of the type through its own variable only, then keeps one in the
-- object's private variable; the calling process holds an object of the
-- same type meanwhile, and calls the procedure itself first (its body
-- lowered for that call before the method's). Each object keeps its own
-- value (audit r20b H1, r20c H2: the process's object was lost or written
-- in the protected object's).
package bf_vhdl_protected_method_invoker_only_heap_pkg is
  type iarr is array (natural range <>) of integer;
  type iarr_ptr is access iarr;
  procedure tmp(n : integer; r : out integer);
  type acc_t is protected
    procedure add(n : integer);
    impure function sum return integer;
  end protected;
end package;
package body bf_vhdl_protected_method_invoker_only_heap_pkg is
  procedure tmp(n : integer; r : out integer) is
    variable t : iarr_ptr;
  begin
    t := new iarr(0 to n);
    for i in t'range loop t(i) := i; end loop;
    r := t(n);
    deallocate(t);
  end procedure;
  type acc_t is protected body
    variable pa : iarr_ptr;
    procedure add(n : integer) is
      variable r : integer;
    begin
      tmp(n, r);
      if pa = null then
        pa := new iarr'(0 => r, 1 => 0);
      else
        pa(1) := pa(1) + r;
      end if;
    end procedure;
    impure function sum return integer is
    begin
      return pa(0) * 100 + pa(1);
    end function;
  end protected body;
end package body;
use work.bf_vhdl_protected_method_invoker_only_heap_pkg.all;
entity bf_vhdl_protected_method_invoker_only_heap is
end entity;

architecture sim of bf_vhdl_protected_method_invoker_only_heap is
  shared variable first : acc_t;
begin
  process
    variable mine : iarr_ptr;
    variable r, own : integer := 0;
  begin
    mine := new iarr'(7, 8);
    for i in 1 to 3 loop
      tmp(i, r);
      own := own + r;
      first.add(i);
      mine(i mod 2) := mine(i mod 2) + 1;
      wait for 1 ns;
    end loop;
    assert own = 6 report "own " & integer'image(own) severity failure;
    assert first.sum = 105 report "first " & integer'image(first.sum) severity failure;
    assert mine(0) = 8 and mine(1) = 10
      report "mine " & integer'image(mine(0)) & " " & integer'image(mine(1)) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_protected_method_reentry_heap ====
-- IEEE 1076-2008 5.4.1, 5.6.2: a protected method calls a plain procedure
-- that allocates an object of a package access type and calls another
-- method of the same object, which grows the object's private array; the
-- outer method then grows it again. Each step sees the objects the others
-- allocated (one collection per access type).
-- nvc 1.23.1: PASS. xsim 2025.2.1 crashes elaborating the two packages'
-- mutual dependency; the same design with the object and the helper in the
-- first package (which nvc refuses: the object precedes the body) gives
-- sum 600 and count 9 there too.
package bf_vhdl_protected_method_reentry_heap_types is
  type iarr is array (natural range <>) of integer;
  type iarr_ptr is access iarr;
  procedure grow(variable a : inout iarr_ptr; n : integer);
  type acc_t is protected
    procedure add(n : integer);
    procedure push(n : integer);
    impure function sum return integer;
    impure function count return natural;
  end protected;
end package;

package bf_vhdl_protected_method_reentry_heap_objects is
  use work.bf_vhdl_protected_method_reentry_heap_types.all;
  shared variable acc : acc_t;
  procedure helper(n : integer);
end package;

package body bf_vhdl_protected_method_reentry_heap_objects is
  use work.bf_vhdl_protected_method_reentry_heap_types.all;
  procedure helper(n : integer) is
    variable tmp : iarr_ptr;
  begin
    grow(tmp, n);
    acc.push(tmp(0) * 100);
    deallocate(tmp);
  end procedure;
end package body;

use work.bf_vhdl_protected_method_reentry_heap_objects.all;

package body bf_vhdl_protected_method_reentry_heap_types is
  procedure grow(variable a : inout iarr_ptr; n : integer) is
    variable t : iarr_ptr;
  begin
    if a = null then
      a := new iarr'(0 => n);
      return;
    end if;
    t := new iarr(0 to a'length);
    t(0 to a'length - 1) := a.all;
    t(a'length) := n;
    deallocate(a);
    a := t;
  end procedure;

  type acc_t is protected body
    variable pa : iarr_ptr;
    procedure push(n : integer) is
    begin
      grow(pa, n);
    end procedure;
    procedure add(n : integer) is
    begin
      grow(pa, n);
      helper(n);
      grow(pa, -n);
    end procedure;
    impure function sum return integer is
      variable s : integer := 0;
    begin
      for i in pa'range loop
        s := s + pa(i);
      end loop;
      return s;
    end function;
    impure function count return natural is
    begin
      return pa'length;
    end function;
  end protected body;
end package body;

use work.bf_vhdl_protected_method_reentry_heap_objects.all;

entity bf_vhdl_protected_method_reentry_heap is
end entity;

architecture sim of bf_vhdl_protected_method_reentry_heap is
begin
  process
  begin
    for i in 1 to 3 loop
      acc.add(i);
    end loop;
    assert acc.sum = 600 and acc.count = 9
      report "sum " & integer'image(acc.sum) & " count " & integer'image(acc.count)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_protected_narrow_nine_valued ====
-- Also run alone (top bf_vhdl_protected_narrow_nine_valued) by a kernel fast-path test in tests/fixtures/vhdl/; its counters
-- are this design's: keep it a top of its own here.
-- IEEE 1076-2008 5.6.2, 16.7: a protected object's private arrays of
-- records of 64 bits or less with std_logic fields keep all nine values of
-- each element when its methods read and write one field (fsim reads and
-- writes such fields in place; audit r23 F1 found the narrow part reads
-- losing 'U' and the weak values), next to a wider record, an array of
-- vectors and a single record.
library ieee;
use ieee.std_logic_1164.all;

package bf_vhdl_protected_narrow_nine_valued_pkg is
  type inner is record a : std_logic; b : natural; d : std_logic_vector(2 downto 0); end record;
  type wide is record a : std_logic; b : natural; d : std_logic_vector(39 downto 0); end record;
  type carr is array (3 downto 1) of inner;
  type warr is array (3 downto 1) of wide;
  type sarr is array (3 downto 1) of std_logic_vector(3 downto 0);
  type pt is protected
    impure function g(k : natural) return string;
    procedure set(k : natural);
  end protected;
end package;

package body bf_vhdl_protected_narrow_nine_valued_pkg is
  type pt is protected body
    variable ca : carr := (others => (a => 'U', b => 0, d => "UUU"));
    variable ci : carr;
    variable wa : warr := (others => (a => 'U', b => 0, d => (others => 'U')));
    variable sa : sarr := (others => "UUUU");
    variable r : inner := ('U', 0, "UUU");
    impure function g(k : natural) return string is
    begin
      return "narrow " & std_logic'image(ca(k).a) & integer'image(ca(k).b) & std_logic'image(ca(k).d(2))
        & " init " & std_logic'image(ci(k).a) & integer'image(ci(k).b) & std_logic'image(ci(k).d(2))
        & " wide " & std_logic'image(wa(k).a) & integer'image(wa(k).b) & std_logic'image(wa(k).d(2))
        & " slv " & std_logic'image(sa(k)(2)) & " rec " & std_logic'image(r.a) & std_logic'image(r.d(1));
    end;
    procedure set(k : natural) is
    begin
      ca(k).a := 'H'; ca(k).d(2) := 'W'; ci(k).a := 'L'; ci(k).d(2) := '-';
      wa(k).a := 'H'; wa(k).d(2) := 'Z'; sa(k)(2) := 'L'; r.a := 'W'; r.d(1) := 'U';
    end;
  end protected body;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_protected_narrow_nine_valued_pkg.all;

entity bf_vhdl_protected_narrow_nine_valued is
end entity;

architecture sim of bf_vhdl_protected_narrow_nine_valued is
  shared variable sp : pt;
begin
  process
    constant at_start : string := "narrow 'U'0'U' init 'U'0'U' wide 'U'0'U' slv 'U' rec 'U''U'";
    constant once_set : string := "narrow 'H'0'W' init 'L'0'-' wide 'H'0'Z' slv 'L' rec 'W''U'";
  begin
    -- (Many calls, so the methods' compiled code runs too.)
    for k in 1 to 300 loop
      assert sp.g(2) = at_start report "at start: " & sp.g(2) severity failure;
    end loop;
    sp.set(2);
    for k in 1 to 300 loop
      assert sp.g(2) = once_set report "once set: " & sp.g(2) severity failure;
      sp.set(2);
    end loop;
    -- Element 1 untouched (r is one record, set above).
    assert sp.g(1) = "narrow 'U'0'U' init 'U'0'U' wide 'U'0'U' slv 'U' rec 'W''U'"
      report "untouched: " & sp.g(1) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_protected_nine_valued_elements ====
-- Also run alone (top bf_vhdl_protected_nine_valued_elements) by a kernel fast-path test in tests/fixtures/vhdl/; its counters
-- are this design's: keep it a top of its own here.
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


-- ==== bf_vhdl_protected_nine_valued_fields ====
-- IEEE 1076-2008 5.6, 6.4.2.4, 10.6.2, 16.7: private variables of a
-- protected object with STD_ULOGIC subelements (a scalar, vectors narrower
-- and wider than a word, an array of vectors and a record) keep all nine
-- values through whole, element and slice assignments and reads, and through
-- in and inout actuals (closure item I6-2-B3).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_protected_nine_valued_fields is
end entity;

architecture sim of bf_vhdl_protected_nine_valued_fields is
  type store is protected
    procedure put(i : natural; v : std_ulogic);
    procedure rotate(variable carry : inout std_ulogic);
    procedure fill(v : std_ulogic);
    impure function bit_at(i : natural) return std_ulogic;
    impure function narrow return std_ulogic_vector;
    impure function wide return std_ulogic_vector;
    impure function row(i : natural) return std_ulogic_vector;
    impure function tail return std_ulogic_vector;
    impure function count return unsigned;
    impure function last return std_ulogic;
  end protected;

  type store is protected body
    type rec is record
      flag : std_ulogic;
      data : std_ulogic_vector(8 downto 0);
      n : natural;
    end record;
    type rows is array (0 to 3) of std_ulogic_vector(0 to 8);
    variable one : std_ulogic;
    variable n9 : std_ulogic_vector(8 downto 0);
    variable w99 : std_ulogic_vector(98 downto 0);
    variable m : rows := (others => "UX01ZWLH-");
    variable r : rec := ('-', (others => 'W'), 0);
    variable k : unsigned(11 downto 0) := (others => '0');

    procedure put(i : natural; v : std_ulogic) is
    begin
      one := v;
      n9(i mod 9) := v;
      w99((i * 37) mod 99) := v;
      m(i mod 4)(i mod 9) := v;
      r.flag := v;
      r.data(8 downto 1) := r.data(7 downto 0);
      r.data(0) := v;
      r.n := r.n + 1;
      k := k + 1;
    end procedure;

    procedure rotate(variable carry : inout std_ulogic) is
      variable out_bit : std_ulogic;
    begin
      out_bit := w99(98);
      w99 := w99(97 downto 0) & carry;
      carry := out_bit;
    end procedure;

    procedure fill(v : std_ulogic) is
    begin
      n9 := (others => v);
      w99(70 downto 60) := (others => v);
    end procedure;

    impure function bit_at(i : natural) return std_ulogic is
    begin
      return w99(i);
    end function;

    impure function narrow return std_ulogic_vector is
    begin
      return n9;
    end function;

    impure function wide return std_ulogic_vector is
    begin
      return w99;
    end function;

    impure function row(i : natural) return std_ulogic_vector is
    begin
      return m(i);
    end function;

    impure function tail return std_ulogic_vector is
    begin
      return r.data & r.flag;
    end function;

    impure function count return unsigned is
    begin
      return k;
    end function;

    impure function last return std_ulogic is
    begin
      return one;
    end function;
  end protected body;

  shared variable s : store;
  signal clk : std_ulogic := '0';
begin
  process
    type rows is array (0 to 3) of std_ulogic_vector(0 to 8);
    constant nine : std_ulogic_vector(0 to 8) := "UX01ZWLH-";
    variable n9 : std_ulogic_vector(8 downto 0);
    variable w99 : std_ulogic_vector(98 downto 0);
    variable m : rows := (others => "UX01ZWLH-");
    variable data : std_ulogic_vector(8 downto 0) := (others => 'W');
    variable c, d, v : std_ulogic;
  begin
    assert s.last = 'U' and s.narrow = n9 and s.wide = w99 and s.tail = "WWWWWWWWW-"
      report "initial values" severity failure;
    for i in 0 to 2999 loop
      v := nine((i * 5 + i / 9) mod 9);
      s.put(i, v);
      n9(i mod 9) := v;
      w99((i * 37) mod 99) := v;
      m(i mod 4)(i mod 9) := v;
      data := data(7 downto 0) & v;
      if i mod 7 = 3 then
        c := nine(i mod 9);
        d := w99(98);
        w99 := w99(97 downto 0) & c;
        s.rotate(c);
        assert c = d report "carry at " & integer'image(i) severity failure;
      end if;
      if i mod 50 = 49 then
        s.fill(v);
        n9 := (others => v);
        w99(70 downto 60) := (others => v);
      end if;
      assert s.last = v report "scalar at " & integer'image(i) severity failure;
      assert s.narrow = n9 report "narrow at " & integer'image(i) severity failure;
      assert s.wide = w99 report "wide at " & integer'image(i) severity failure;
      assert s.bit_at(i mod 99) = w99(i mod 99) report "bit at " & integer'image(i)
        severity failure;
      assert s.row(i mod 4) = m(i mod 4) report "row at " & integer'image(i)
        severity failure;
      assert s.tail = data & v report "record at " & integer'image(i) severity failure;
      clk <= not clk;
      wait for 1 ns;
    end loop;
    assert s.count = to_unsigned(3000, 12) severity failure;
    report to_string(s.narrow) & " " & to_string(s.tail) & " " & to_string(s.wide);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_protected_private_line ====
-- IEEE 1076-2008 16.4, 6.4.2.4: a protected type's private LINE variable
-- without an initial value is null: TEXTIO's first WRITE through it gives
-- exactly the text written (no leading characters), in every object of
-- the type.
use std.textio.all;

entity bf_vhdl_protected_private_line is
end entity;

architecture sim of bf_vhdl_protected_private_line is
  type p_t is protected
    procedure note(s : string);
    impure function is_null return boolean;
    impure function show return string;
  end protected;
  type p_t is protected body
    variable l : line;
    procedure note(s : string) is
    begin
      write(l, s);
    end procedure;
    impure function is_null return boolean is
    begin
      return l = null;
    end function;
    impure function show return string is
    begin
      if l = null then
        return "<null>";
      end if;
      return l.all;
    end function;
  end protected body;
  shared variable p, q : p_t;
begin
  process
    variable ok : boolean := true;
  begin
    ok := ok and p.is_null and p.show = "<null>";
    p.note("ab");
    ok := ok and p.show = "ab" and not p.is_null;
    p.note("cd");
    ok := ok and p.show = "abcd";
    q.note("xyz");
    ok := ok and q.show = "xyz" and p.show = "abcd";
    if ok then
      report "PASS";
    else
      report "FAIL p=[" & p.show & "] q=[" & q.show & "]";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_protected_recursive_member_write ====
-- IEEE 1076-2008 5.6.2, 4.2.2.1: a private procedure of a protected body
-- calling itself (UVVM func_cov_pkg add_bins_recursive) updates the object's
-- variable at each level; every write is the object's, so the count after
-- add(n) grows by 2**n. fsim lost the writes of a recursive activation (the
-- caller's frame restore put back its stale cached member). nvc 1.23.1 and
-- Vivado xsim 2025.2.1: PASS.
package bf_prmw_pkg is
  type t_counter is protected
    procedure add(constant depth : in natural);
    impure function get return natural;
  end protected;
end package;
package body bf_prmw_pkg is
  type t_counter is protected body
    variable priv_count : natural := 0;
    procedure add_recursive(constant level : in integer; constant depth : in natural) is
    begin
      for i in 0 to 1 loop
        if level = depth - 1 then
          priv_count := priv_count + 1;
        else
          add_recursive(level + 1, depth);
        end if;
      end loop;
    end procedure;
    procedure add(constant depth : in natural) is
    begin
      add_recursive(0, depth);
    end procedure;
    impure function get return natural is
    begin
      return priv_count;
    end function;
  end protected body;
end package body;
use work.bf_prmw_pkg.all;
entity bf_vhdl_protected_recursive_member_write is end entity;
architecture a of bf_vhdl_protected_recursive_member_write is
  shared variable c : t_counter;
begin
  process
  begin
    c.add(1);
    report "after depth 1: " & integer'image(c.get);
    c.add(2);
    report "after depth 2: " & integer'image(c.get);
    c.add(3);
    report "after depth 3: " & integer'image(c.get);
    assert c.get = 2 + 4 + 8 report "fail" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_protected_method_alias ====
-- IEEE 1076-2008 6.6.3 and 5.6.2: an alias with a signature of a method of
-- a protected-type object denotes that method; a call through the alias
-- calls the method of that object, as a call `pt.increment` does.
package vhdl_protected_method_alias_pkg is
  type counter is protected
    procedure increment;
    impure function value return integer;
  end protected;
end package;

package body vhdl_protected_method_alias_pkg is
  type counter is protected body
    variable v : integer := 0;
    procedure increment is
    begin
      v := v + 1;
    end procedure;
    impure function value return integer is
    begin
      return v;
    end function;
  end protected body;
end package body;

use work.vhdl_protected_method_alias_pkg.all;

entity vhdl_protected_method_alias is
end entity;

architecture a of vhdl_protected_method_alias is
  shared variable pt : counter;
  alias inc is pt.increment [];
  alias val is pt.value [return integer];
begin
  process
  begin
    inc;
    inc;
    pt.increment;
    if val = 3 and pt.value = 3 then
      report "PASS";
    else
      report "FAIL " & integer'image(val) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== m44_psl_scalar_conditions ====
-- IEEE 1850-2010 5.1.2 (IEEE 1076-2019 9.2.9, 12.5): a PSL Boolean on
-- scalar signals is a VHDL condition typed like any expression. The
-- predefined std_ulogic "=" is the enumeration equality, so 'X' = 'X' is
-- TRUE and 'H' = '1' is FALSE; a visible user "=" of a user type is the
-- one overload resolution picks. Every directive here holds. The values
-- were checked on Vivado xsim 2025.2.1 with the equivalent clocked VHDL
-- assertions (xsim has no VHDL PSL).
library ieee;
use ieee.std_logic_1164.all;

package m44_psl_scalar_conditions_pkg is
  type level is (low, mid, high);
  -- Two levels are equal when both are high or neither is.
  function "=" (l, r : level) return boolean;
end package;

package body m44_psl_scalar_conditions_pkg is
  function "=" (l, r : level) return boolean is
  begin
    return (level'pos(l) = 2) = (level'pos(r) = 2);
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.m44_psl_scalar_conditions_pkg.all;

entity m44_psl_scalar_conditions is
end entity;

architecture a of m44_psl_scalar_conditions is
  signal clk : bit := '0';
  signal x, y : std_ulogic := 'X';
  signal h : std_ulogic := 'H';
  signal p, q : level := low;
  -- psl default clock is rising_edge(clk);
begin
  -- psl metavalue_equal : assert always (x = y);
  -- psl weak_high : assert always not (h = '1');
  -- psl user_equal : assert always (p = q);
  process
  begin
    q <= mid;
    for i in 1 to 3 loop
      wait for 1 ns;
      clk <= '1';
      wait for 5 ns;
      clk <= '0';
      wait for 4 ns;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_h6_q02b_type_mark ====
-- IEEE 1076-2008 15.4.3, 6.3, 8.3: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): extended type marks, selected through a package. Gate BE H6 LRM-risk probe q02b_type_mark. Vivado xsim 2025.2.1 passes.
package \Pk.x\ is
  type t is range 0 to 9;
  type \T.y\ is range 0 to 3;
end package;
use work.\Pk.x\.all;
entity q02b_type_mark is end entity;
architecture t of q02b_type_mark is
  signal a : work.\Pk.x\.t := 5;
  signal b : \T.y\ := 2;
  signal c : work.\Pk.x\.\T.y\ := 3;
begin
  process begin wait for 1 ns; if a = 5 and b = 2 and c = 3 and \T.y\'high = 3 then report "PASS"; else report "FAIL"; end if; wait; end process;
end architecture;


-- ==== bf_vhdl_qualified_literal_concatenation_constant_slices ====
-- A constant initialized by an element concatenated with a string literal
-- qualified by STD_LOGIC_VECTOR or INTEGER_VECTOR has its value's length and
-- index range (9.2.5, 9.3.5); slices of it by a formal's range compare with a
-- null constant and with each other (9.2.3).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_qualified_literal_concatenation_constant_slices is
end entity;

architecture sim of bf_vhdl_qualified_literal_concatenation_constant_slices is
  constant ku : std_logic_vector := std_ulogic'('W') & std_logic_vector'("10XZ01UH");
  constant cn : std_logic_vector(3 to 2) := (others => 'W');
  constant bu : bit_vector := bit'('1') & bit_vector'("0110");
  constant bn : bit_vector(5 to 4) := (others => '0');
begin
  process
    variable v24 : std_logic_vector(2 to 4);
    variable b13 : bit_vector(1 to 3);
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
    procedure u(x : std_logic_vector; y : bit_vector) is
    begin
      check(ku'length = 9 and ku'left = 0 and ku'right = 8, "ku bounds");
      check(ku(x'range) /= cn, "slice /= null");
      check(not (ku(x'range) = cn), "slice = null");
      check(not (cn = ku(x'range)), "null = slice");
      check(not (ku(x'range) < cn), "slice < null");
      check(cn < ku(x'range), "null < slice");
      check(ku(x'range) = "0XZ", "slice value");
      check(ku(2 to 4) /= cn, "static slice /= null");
      check(bu(y'range) /= bn, "bit slice /= null");
      check(bu(y'range) = "011", "bit slice value");
    end procedure;
  begin
    u(v24, b13);
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_qualified_runtime_slice_actual ====
-- T'(x) with T an unconstrained array subtype is x's value with x's index
-- range (9.3.5): passed to an unconstrained formal, the formal takes the
-- range of a slice whose bounds only run time gives (4.2.2.2).
entity bf_vhdl_qualified_runtime_slice_actual is end;
architecture sim of bf_vhdl_qualified_runtime_slice_actual is
  subtype tb is bit_vector;
  function lb(s : bit_vector) return integer is begin return s'left * 10 + s'right; end;
  function id(s : bit_vector) return bit_vector is begin return s; end;
begin
  process
    variable vb : bit_vector(1 to 8) := "10110100"; variable wb : bit_vector(8 downto 1) := "10110100";
    variable r3 : bit_vector(1 to 3);
    variable p : integer := 5; variable q : integer := 7;
  begin
    r3 := id(tb'(vb(p to q)));
    assert r3 = "010" report "value" severity failure;
    assert lb(tb'(vb(p to q))) = 57 report "ascending" severity failure;
    assert lb(tb'(wb(q downto p))) = 75 report "descending" severity failure;
    assert lb(id(tb'(vb(p to q)))) = 57 report "through call" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_qualified_runtime_slice_relations ====
-- A slice qualified by an unconstrained subtype of BIT_VECTOR keeps the
-- slice's value and index range (9.3.5), whether its range is written with
-- run-time bounds or is a function result's 'RANGE; a slice by such a
-- 'RANGE compares with a value of static length (9.2.3).
entity bf_vhdl_qualified_runtime_slice_relations is
end entity;

architecture sim of bf_vhdl_qualified_runtime_slice_relations is
  subtype T is bit_vector;
  constant c8 : T(1 to 8) := "10110100";
  constant c3 : T(1 to 3) := "011";
  function mk(l, r : integer) return T is
    variable a : T(l to r) := (others => '1');
  begin
    return a;
  end function;
begin
  process
    variable v8 : T(1 to 8) := "10110100";
    variable k : integer := 2;
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
  begin
    check(T'(v8(k to 4)) = c3, "qualified run-time slice =");
    check(not (T'(v8(k to 4)) /= c3), "qualified run-time slice /=");
    check(T'(v8(mk(2, 4)'range)) = c3, "qualified call-range slice");
    check(T'(c8(mk(2, 4)'range)) = c3, "qualified constant call-range slice");
    check(c8(mk(2, 4)'range) = c3, "constant call-range slice");
    check(v8(mk(2, 4)'range) = v8(2 to 4), "variable call-range slice");
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;
