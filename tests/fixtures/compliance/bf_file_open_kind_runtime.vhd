-- fsim: top=bf_file_open_kind_runtime(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.5.2: FILE_OPEN's OPEN_KIND is an ordinary in-mode
-- constant parameter, so its actual need not be static; the file opens in
-- the mode the actual's value names when the call executes (a variable
-- here, and a formal in a subprogram body lowered once for all its calls,
-- gate BF P2). nvc 1.23.1 and Vivado xsim 2025.2.1 read back "second" and
-- give OPEN_OK.
use std.textio.all;

entity bf_file_open_kind_runtime is
end entity;

architecture test of bf_file_open_kind_runtime is
  procedure open_as(file f : text; name : string; kind : file_open_kind) is
  begin
    file_open(f, name, kind);
  end procedure;
begin
  process
    file f : text;
    variable kind : file_open_kind := write_mode;
    variable l : line;
    variable status : file_open_status;
  begin
    file_open(f, "bf_file_open_kind_runtime.txt", kind);
    write(l, string'("first"));
    writeline(f, l);
    file_close(f);
    kind := append_mode;
    open_as(f, "bf_file_open_kind_runtime.txt", kind);
    write(l, string'("second"));
    writeline(f, l);
    file_close(f);
    kind := read_mode;
    file_open(status, f, "bf_file_open_kind_runtime.txt", kind);
    assert status = open_ok report "FAIL status " & file_open_status'image(status)
      severity failure;
    readline(f, l);
    assert l.all = "first" report "FAIL first line '" & l.all & "'"
      severity failure;
    readline(f, l);
    assert l.all = "second" report "FAIL appended line '" & l.all & "'"
      severity failure;
    file_close(f);
    report "PASS";
    wait;
  end process;
end architecture;
