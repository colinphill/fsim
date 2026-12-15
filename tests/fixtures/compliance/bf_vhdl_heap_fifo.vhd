-- fsim: top=bf_vhdl_heap_fifo(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A protected FIFO of designated objects (IEEE 1076-2008 5.4.3 allocators,
-- DEALLOCATE of the oldest; 5.6.2 protected types), as UVVM's generic
-- queue keeps its entries: many objects allocated and freed in FIFO
-- order, with wide payloads, keep their values and links across waits.
entity bf_vhdl_heap_fifo is
end entity;

architecture sim of bf_vhdl_heap_fifo is
  function payload_of(n : natural) return bit_vector is
    variable v : bit_vector(199 downto 0) := (others => '0');
  begin
    for i in 0 to 199 loop
      if (n + i) mod 3 = 0 or (n * 7 + i) mod 11 = 0 then
        v(i) := '1';
      end if;
    end loop;
    return v;
  end function;

  type t_fifo is protected
    procedure push(id : natural);
    impure function pop return natural;
    impure function size return natural;
  end protected;

  type t_fifo is protected body
    type t_node;
    type t_node_ptr is access t_node;
    type t_node is record
      id      : natural;
      payload : bit_vector(199 downto 0);
      next_n  : t_node_ptr;
    end record;
    variable first : t_node_ptr := null;
    variable last  : t_node_ptr := null;
    variable count : natural := 0;
    procedure push(id : natural) is
    begin
      if last = null then
        last := new t_node'(id, payload_of(id), null);
        first := last;
      else
        last.next_n := new t_node'(id, payload_of(id), null);
        last := last.next_n;
      end if;
      count := count + 1;
    end procedure;
    impure function pop return natural is
      variable old : t_node_ptr := first;
      variable id  : natural;
    begin
      id := old.id;
      assert old.payload = payload_of(id) report "wrong payload" severity failure;
      first := old.next_n;
      if first = null then
        last := null;
      end if;
      deallocate(old);
      count := count - 1;
      return id;
    end function;
    impure function size return natural is
    begin
      return count;
    end function;
  end protected body;

  shared variable fifo : t_fifo;
  signal tick : bit := '0';
begin
  tick <= not tick after 1 ns when now < 400 ns;

  process
    variable next_id, expect, total : natural := 0;
  begin
    for round in 0 to 299 loop
      wait on tick;
      for k in 0 to 2 loop
        fifo.push(next_id);
        next_id := next_id + 1;
      end loop;
      if round > 20 then
        for k in 0 to 1 + round mod 2 loop
          exit when fifo.size = 0;
          assert fifo.pop = expect report "wrong order" severity failure;
          total := total + expect;
          expect := expect + 1;
        end loop;
      end if;
    end loop;
    report "count=" & integer'image(fifo.size) & " total=" & integer'image(total);
    while fifo.size /= 0 loop
      assert fifo.pop = expect report "wrong tail order" severity failure;
      expect := expect + 1;
    end loop;
    assert expect = next_id report "lost entries" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
