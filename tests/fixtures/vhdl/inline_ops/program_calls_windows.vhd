-- SPDX-License-Identifier: Apache-2.0
-- Nested procedures read and write variables of the procedure that encloses
-- them by up-level reference (IEEE 1076-2019 4.2.1, 12.1), called 2000 times
-- per run of the enclosing procedure from a clocked process. One nested
-- procedure has an out formal whose actual is the very variable it also
-- writes by up-level reference: the formal's value is copied to the actual
-- on return (4.2.2.2), so it is the one the variable keeps. Once the
-- callers' code compiles, every nested call runs directly from it, never
-- through the kernel's helper. The expected values are nvc 1.23.1's.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package program_calls_windows_pkg is
    procedure churn(seed : in unsigned(31 downto 0); result : out unsigned(31 downto 0);
                    count : out integer);
end package;

package body program_calls_windows_pkg is
    procedure churn(seed : in unsigned(31 downto 0); result : out unsigned(31 downto 0);
                    count : out integer) is
        variable acc : unsigned(31 downto 0) := seed;
        variable steps : integer := 0;
        variable lanes : std_logic_vector(7 downto 0) := x"5A";

        procedure bump(k : in integer) is
        begin
            acc := rotate_left(acc, 3) xor to_unsigned((k * 40503) mod 65536, 32);
            lanes := lanes(6 downto 0) & (lanes(7) xor acc(0));
            steps := steps + 1;
        end procedure;

        procedure take(x : out integer) is
        begin
            -- Up-level write first; the formal's copy-back overwrites it.
            steps := steps + 1000;
            x := steps mod 7;
        end procedure;
    begin
        -- The out formal holds 'U' until assigned (IEEE 1076-2019 4.2.2.1),
        -- and every window copies it in; an unknown there keeps the nested
        -- programs' two-state code from running directly, so it starts known.
        result := (others => '0');
        for i in 0 to 1999 loop
            bump(i);
            if i mod 500 = 499 then
                take(steps);
            end if;
        end loop;
        result := acc xor resize(unsigned(lanes), 32);
        count := steps;
    end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.program_calls_windows_pkg.all;

entity top is
end entity;

architecture test of top is
    signal clk : std_logic := '0';
    signal acc : unsigned(31 downto 0) := x"01234567";
    signal steps : integer := 0;
begin
    clk <= not clk after 5 ns when now < 500 ns;

    step : process (clk)
        variable r : unsigned(31 downto 0);
        variable n : integer;
    begin
        if rising_edge(clk) then
            churn(acc, r, n);
            acc <= r;
            steps <= n;
        end if;
    end process;

    check : process
    begin
        wait for 12 ns;
        report "calls windows early acc=" & to_hstring(acc) & " steps=" & integer'image(steps);
        wait for 1 us;
        report "calls windows final acc=" & to_hstring(acc) & " steps=" & integer'image(steps);
        wait;
    end process;
end architecture;
