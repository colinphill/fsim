-- SPDX-License-Identifier: Apache-2.0
-- Procedures nested in a package procedure reach its variables through the
-- static link (IEEE 1076-2019 4.3, 12.1), here only as operands of STD.ENV
-- operations (16.5): the status DIR_DELETEDIR returns, a TIME_RECORD and
-- the fractional digits TO_STRING formats it with, a TIME converted to
-- seconds and seconds converted back. Each call reads and writes those
-- variables as nvc 1.23.1 does.
use std.env.all;

package program_calls_windows_env_pkg is
    procedure outer(seed : integer);
end package;

package body program_calls_windows_env_pkg is
    procedure outer(seed : integer) is
        variable other : integer := 1;
        variable st : dir_delete_status := status_error;
        variable tr : time_record := gmtime(86400.0 * 400.0);
        variable digs : integer := seed - 7;
        variable tt : time := seed * 1 ns;
        variable rr : real := 0.0;
        variable secs : real := 2.5;
        variable back : time := 0 ns;

        procedure note_call is
        begin
            other := other + 1;
        end procedure;

        procedure remove is
        begin
            dir_deletedir("program_calls_windows_env_no_such_dir", false, st);
        end procedure;

        procedure stamp is
        begin
            report "calls stamp " & to_string(tr, digs);
        end procedure;

        procedure to_seconds is
        begin
            rr := time_to_seconds(tt);
        end procedure;

        procedure from_seconds is
        begin
            back := seconds_to_time(secs);
        end procedure;
    begin
        note_call;
        remove;
        report "calls remove " & dir_delete_status'image(st);
        stamp;
        to_seconds;
        report "calls seconds " & integer'image(integer(rr * 1.0e9));
        from_seconds;
        report "calls time " & time'image(back);
        report "calls other " & integer'image(other);
    end procedure;
end package body;

use work.program_calls_windows_env_pkg.all;

entity top is
end entity;

architecture test of top is
begin
    process
    begin
        wait for 1 ns;
        outer(10);
        outer(9);
        wait;
    end process;
end architecture;
