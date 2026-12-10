-- SPDX-License-Identifier: Apache-2.0
-- Calls of a package function's two-state program copy (REPLAN R7 S7) with
-- actuals that hold 'U' and 'X' elements (IEEE 1076-2019 16.8.5.2
-- numeric_std): generated code calls the copy's code directly only while
-- its registers would hold known values (REPLAN C1 B1); the other calls
-- take the kernel's helper and the full code. (Weak actuals give a copy
-- whose code is never two-state.) The expected values are nvc 1.23.1's.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package program_calls_marks_pkg is
    function mix(a : unsigned(15 downto 0); b : unsigned(15 downto 0)) return unsigned;
end package;

package body program_calls_marks_pkg is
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
use work.program_calls_marks_pkg.all;

entity top is
end entity;

architecture test of top is
    signal clk : std_logic := '0';
    signal u : unsigned(15 downto 0);
    signal k : unsigned(15 downto 0) := x"BEEF";
    signal x : unsigned(15 downto 0) := x"00F0";
    signal ru : unsigned(15 downto 0);
    signal rk : unsigned(15 downto 0);
    signal rx : unsigned(15 downto 0);
begin
    clk <= not clk after 5 ns when now < 200 ns;
    u <= x"0F0F" after 35 ns, x"F00F" after 95 ns;
    x(3) <= 'X' after 52 ns, '1' after 82 ns;
    k <= x"0123" after 120 ns;

    step : process (clk)
    begin
        if rising_edge(clk) then
            ru <= mix(u, x"00A5");
            rk <= mix(k, x"00A5");
            rx <= mix(x, x"00A5");
        end if;
    end process;

    check : process
    begin
        for cycle in 0 to 18 loop
            wait until falling_edge(clk);
            report "calls " & integer'image(cycle) & " ru=" & to_string(ru)
                & " rk=" & to_string(rk) & " rx=" & to_string(rx);
        end loop;
        wait;
    end process;
end architecture;
