-- fsim-expect-run: top=bf_vhdl_string_formal_element_write_out_of_range std=2008
-- fsim-expect-text: index outside of the index range of a STRING
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4: the index of an indexed name must belong to the
-- index range of its prefix; an element of a STRING formal written outside
-- it is an error when the assignment executes (audit r47 P2: the write was
-- dropped and the run went on).
entity bf_vhdl_string_formal_element_write_out_of_range is end;
architecture sim of bf_vhdl_string_formal_element_write_out_of_range is
  procedure put(w : inout string; i : integer) is
  begin
    w(i) := 'x';
  end;
begin
  process
    variable u : string(1 to 2) := "ab";
  begin
    put(u, 2);
    assert u = "ax" report "in range" severity failure;
    put(u, 5);
    report "not reached";
    wait;
  end process;
end;
