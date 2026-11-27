-- fsim: top=vhdl_file_formal_package_file_20261126(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.1, 6.5.7.1: the actual of a formal of class file is
-- a file name: STD.TEXTIO's OUTPUT, declared in a package, and an alias of
-- it are such actuals (a file has no mode, 6.5.2). Expected values from the
-- LRM; also run on Vivado xsim 2025.2.1 (prints both lines, then PASS).
use std.textio.all;

entity vhdl_file_formal_package_file_20261126 is
end entity;

architecture test of vhdl_file_formal_package_file_20261126 is
    procedure put(file f : text; s : string) is
        variable l : line;
    begin
        write(l, s);
        writeline(f, l);
    end procedure;
    alias screen is output;
begin
    process
    begin
        put(output, "file formal: OUTPUT");
        put(screen, "file formal: alias of OUTPUT");
        report "PASS";
        wait;
    end process;
end architecture;
