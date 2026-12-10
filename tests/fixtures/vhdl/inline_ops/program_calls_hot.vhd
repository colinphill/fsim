-- SPDX-License-Identifier: Apache-2.0
-- A process calls a package function 100000 times (IEEE 1076-2019 4.2.1).
-- The call's constant argument gives the function a program copy whose
-- code is two-state (REPLAN R7 S7); once the process's code compiles, each
-- call runs the copy's code directly from it (REPLAN C1 B1), never through
-- the kernel's helper. The expected values are nvc 1.23.1's.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package program_calls_hot_pkg is
    function mix(a : unsigned(15 downto 0); b : unsigned(15 downto 0)) return unsigned;
end package;

package body program_calls_hot_pkg is
    function mix(a : unsigned(15 downto 0); b : unsigned(15 downto 0)) return unsigned is
        variable r : unsigned(15 downto 0) := a;
    begin
        for i in 0 to 3 loop
            r := rotate_left(r, 5) + b + to_unsigned(i, 16);
            r := r xor shift_right(r, 3);
        end loop;
        return r;
    end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.program_calls_hot_pkg.all;

entity top is
end entity;

architecture test of top is
    signal clk : std_logic := '0';
    signal acc : unsigned(15 downto 0) := x"1234";
begin
    clk <= not clk after 5 ns when now < 1 ms;

    step : process (clk)
    begin
        if rising_edge(clk) then
            acc <= mix(acc, x"00A5");
        end if;
    end process;

    check : process
    begin
        wait for 52 ns;
        report "calls early acc=" & to_hstring(acc);
        wait for 1 ms;
        report "calls final acc=" & to_hstring(acc);
        wait;
    end process;
end architecture;
