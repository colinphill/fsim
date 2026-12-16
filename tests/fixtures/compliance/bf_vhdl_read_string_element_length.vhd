-- fsim: top=bf_vhdl_read_string_element_length(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.5.2: READ(F, VALUE, LENGTH) of a file of STRING
-- of an element no longer than VALUE replaces VALUE's first elements, keeps
-- the rest, and sets LENGTH to the element's length; VALUE's length never
-- changes.
entity bf_vhdl_read_string_element_length is
end entity;

architecture sim of bf_vhdl_read_string_element_length is
  type text_file is file of string;
begin
  process
    file f : text_file;
    variable s : string(1 to 8) := "ssssssss";
    variable len : natural;
    variable ok : boolean := true;
  begin
    file_open(f, "bf_vhdl_read_string_element_length.bin", write_mode);
    write(f, string'("abcd"));
    file_close(f);
    file_open(f, "bf_vhdl_read_string_element_length.bin", read_mode);
    read(f, s, len);
    ok := ok and s = "abcdssss" and len = 4 and s'length = 8;
    file_close(f);
    if ok then
      report "PASS";
    else
      report "FAIL s=" & s & " len=" & integer'image(len);
    end if;
    wait;
  end process;
end architecture;
