-- fsim: top=bf_vhdl_read_into_heap_field(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.5.2, 8.3: READ's VALUE may be a selected name through an
-- access value (`a.k`, `a.all.k`): the value read goes into the designated
-- record's element; the access value itself is unchanged.
entity bf_vhdl_read_into_heap_field is
end entity;

architecture sim of bf_vhdl_read_into_heap_field is
  type rec is record
    k : integer;
    tag : string(1 to 6);
  end record;
  type rec_ptr is access rec;
  type int_file is file of integer;
begin
  process
    variable a : rec_ptr;
    variable b : rec_ptr;
    variable ok : boolean := true;
    file fo : int_file;
  begin
    a := new rec'(1, "aaaaaa");
    b := a;
    file_open(fo, "bf_vhdl_read_into_heap_field.bin", write_mode);
    write(fo, 42);
    write(fo, 43);
    write(fo, 44);
    file_close(fo);
    file_open(fo, "bf_vhdl_read_into_heap_field.bin", read_mode);
    read(fo, a.k);
    ok := ok and a.k = 42 and a.tag = "aaaaaa" and b.k = 42;
    read(fo, a.all.k);
    ok := ok and a.k = 43 and b.k = 43;
    read(fo, b.k);
    ok := ok and a.k = 44 and a.tag = "aaaaaa";
    file_close(fo);
    deallocate(a);
    if ok then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;
