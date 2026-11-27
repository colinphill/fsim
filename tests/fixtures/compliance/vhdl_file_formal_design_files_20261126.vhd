-- fsim: top=vhdl_file_formal_design_files_20261126(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.1, 6.5.2, 6.5.7.1: the actual of a formal of class
-- file is a file name; a file declared in a package or an architecture, and
-- an alias of one, are such actuals, and the subprogram writes the file the
-- actual denotes. FILE_CLOSE through the formal closes the actual's file.
-- Expected values from the LRM; also run on Vivado xsim 2025.2.1 (PASS).
use std.textio.all;

package vhdl_file_formal_design_files_20261126_pkg is
    file pf : text open write_mode is "vhdl_file_formal_design_files_pkg.txt";
end package;

use std.textio.all;
use work.vhdl_file_formal_design_files_20261126_pkg.all;

entity vhdl_file_formal_design_files_20261126 is
end entity;

architecture test of vhdl_file_formal_design_files_20261126 is
    procedure put(file f : text; s : string) is
        variable l : line;
    begin
        write(l, s);
        writeline(f, l);
    end procedure;
    procedure done(file f : text) is
    begin
        file_close(f);
    end procedure;
    file af : text open write_mode is "vhdl_file_formal_design_files_arch.txt";
    alias ap is pf;
begin
    process
        file rf : text;
        variable l : line;
        variable status : file_open_status;
    begin
        put(pf, "package file");
        put(ap, "alias of package file");
        put(af, "architecture file");
        done(pf);
        done(af);
        file_open(status, rf, "vhdl_file_formal_design_files_pkg.txt",
            read_mode);
        assert status = open_ok severity error;
        readline(rf, l);
        assert l.all = "package file" report l.all severity error;
        readline(rf, l);
        assert l.all = "alias of package file" report l.all severity error;
        file_close(rf);
        file_open(status, rf, "vhdl_file_formal_design_files_arch.txt",
            read_mode);
        assert status = open_ok severity error;
        readline(rf, l);
        assert l.all = "architecture file" report l.all severity error;
        file_close(rf);
        report "PASS";
        wait;
    end process;
end architecture;
