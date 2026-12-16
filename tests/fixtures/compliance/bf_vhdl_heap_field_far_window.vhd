-- fsim: top=bf_vhdl_heap_field_far_window(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.4.3, 8.3: fields read through an access value hold what
-- was written, wherever they sit in the designated record. Here two fields
-- lie more than 4 Mbit from the record's end (the kernel loads a field's
-- words alone only within a 16-bit chunk window and must read such a field
-- whole: audit r17 F1), one field near it.
entity bf_vhdl_heap_field_far_window is
end entity;

architecture sim of bf_vhdl_heap_field_far_window is
  type rec_t is record
    a   : integer;
    b   : integer;
    pad : bit_vector(4194400 downto 0);
    d   : integer;
  end record;
  type rec_ptr is access rec_t;
  type ptr_arr is array (0 to 1) of rec_ptr;
begin
  process
    variable ps : ptr_arr;
    variable bad : natural := 0;
    variable x : integer;
  begin
    for i in ps'range loop
      ps(i) := new rec_t;
      ps(i).a := i + 100;
      ps(i).b := i + 200;
      ps(i).d := i + 300;
    end loop;
    for round in 0 to 2 loop
      for i in ps'range loop
        x := ps(i).a;
        if x /= i + 100 then
          bad := bad + 1;
        end if;
        x := ps(i).b;
        if x /= i + 200 then
          bad := bad + 1;
        end if;
        x := ps(i).d;
        if x /= i + 300 then
          bad := bad + 1;
        end if;
      end loop;
    end loop;
    for i in ps'range loop
      deallocate(ps(i));
    end loop;
    if bad = 0 then
      report "PASS";
    else
      report "FAIL bad=" & integer'image(bad);
    end if;
    wait;
  end process;
end architecture;
