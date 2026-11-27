-- fsim: top=vhdl_function_file_formal_actuals(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.1, 6.5.2, 6.5.7.1: a formal of class file of a
-- function denotes the file object its actual denotes, as for a procedure:
-- an architecture's file object is written and read through function calls
-- (its FILE_CLOSE and FILE_OPEN in the process reach the same object), one
-- only a function call writes is opened by its declaration (14.4.2.5), and
-- STD.TEXTIO.OUTPUT (16.4) is written through a function returning INTEGER
-- and one returning STRING. Values verified on Vivado xsim 2025.2.1.
use std.textio.all;

entity vhdl_function_file_formal_actuals is
end entity;

architecture test of vhdl_function_file_formal_actuals is
  file data : text open write_mode is "vhdl_function_file_formal_actuals.txt";
  file log : text open write_mode is "vhdl_function_file_formal_actuals.log";

  impure function put(file f : text; v : integer) return integer is
    variable l : line;
  begin
    write(l, v);
    writeline(f, l);
    return v;
  end function;

  impure function next_int(file f : text) return integer is
    variable l : line;
    variable v : integer;
  begin
    if endfile(f) then
      return -1;
    end if;
    readline(f, l);
    read(l, v);
    return v;
  end function;

  impure function say(file f : text; s : string) return string is
    variable l : line;
  begin
    write(l, s);
    writeline(f, l);
    return s;
  end function;
begin
  process
    variable a, b, c : integer;
  begin
    a := put(data, 11);
    b := put(data, 22);
    file_close(data);
    file_open(data, "vhdl_function_file_formal_actuals.txt", read_mode);
    a := next_int(data);
    b := next_int(data);
    c := next_int(data);
    assert a = 11 and b = 22 and c = -1
      report "read back " & integer'image(a) & " " & integer'image(b) & " "
        & integer'image(c)
      severity failure;
    assert put(log, 44) = 44 severity failure;
    assert put(output, 33) = 33 severity failure;
    assert say(output, "to output") = "to output" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
