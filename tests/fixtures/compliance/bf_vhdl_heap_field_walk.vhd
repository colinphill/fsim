-- fsim: top=bf_vhdl_heap_field_walk(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
--
-- A protected object's linked list of wide heap records (IEEE 1076-2008
-- 5.4.3, 5.6.2) walked by reading one field of each object at a time (the
-- kernel loads only the field's words of the object: window_wide_reads).
entity bf_vhdl_heap_field_walk is
end entity;

architecture sim of bf_vhdl_heap_field_walk is
  type t_list is protected
    procedure append(v : integer);
    impure function find(v : integer) return integer;
    impure function count return integer;
  end protected;

  type t_list is protected body
    type node;
    type node_ptr is access node;
    type node is record
      payload   : bit_vector(127 downto 0);
      value     : integer;
      next_node : node_ptr;
      tag       : integer;
    end record;
    variable head  : node_ptr := null;
    variable tail  : node_ptr := null;
    variable total : integer  := 0;

    procedure append(v : integer) is
      variable item : node_ptr;
    begin
      item := new node'(payload => (others => '1'), value => v, next_node => null, tag => v * 3);
      if tail = null then
        head := item;
      else
        tail.next_node := item;
      end if;
      tail  := item;
      total := total + 1;
    end procedure;

    -- Walks the list reading one field of each object (its position, or -1).
    impure function find(v : integer) return integer is
      variable item     : node_ptr := head;
      variable position : integer  := 0;
    begin
      while item /= null loop
        if item.value = v then
          return position + item.tag - 3 * v;
        end if;
        item     := item.next_node;
        position := position + 1;
      end loop;
      return -1;
    end function;

    impure function count return integer is
    begin
      return total;
    end function;
  end protected body;

  shared variable list : t_list;
begin
  process
    variable bad : natural := 0;
  begin
    for i in 0 to 199 loop
      list.append(i * 7);
    end loop;
    for round in 1 to 20 loop
      for i in 0 to 199 loop
        if list.find(i * 7) /= i then
          bad := bad + 1;
        end if;
      end loop;
      if list.find(-5) /= -1 then
        bad := bad + 1;
      end if;
    end loop;
    if bad = 0 and list.count = 200 then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;
