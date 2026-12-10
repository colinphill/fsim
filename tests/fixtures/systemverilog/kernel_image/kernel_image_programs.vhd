-- SPDX-License-Identifier: Apache-2.0
-- Kernel image witness (VHDL): a function whose loops are bounded by
-- constant arguments (the field width M and its polynomial), called from
-- several lanes. With shared subprogram programs (FSIM_SHARED_SUBPROGRAMS=1)
-- its invocations group into a program copy specialized on those constants,
-- whose compiled body a restored run takes from the persisted bodies: the
-- copy's in copied registers must be planned the same however the body was
-- obtained (gate BF C1, F-BF-P1B0-AOT-WRONG).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity kernel_image_programs_lane is
    generic (seed : natural := 1);
    port (
        clk : in std_logic;
        rst : in std_logic;
        product : out std_logic_vector(7 downto 0));
end entity;

architecture rtl of kernel_image_programs_lane is
    -- Carry-less multiplication of a and b, reduced modulo the field
    -- polynomial poly (its x**m term implied).
    function field_multiply(a : std_logic_vector; b : std_logic_vector;
                            m : integer; poly : integer)
        return std_logic_vector is
        variable x : std_logic_vector(m-1 downto 0) := a;
        variable y : std_logic_vector(m-1 downto 0) := b;
        variable wide : std_logic_vector(2*m-2 downto 0) := (others => '0');
        variable low : std_logic_vector(m-1 downto 0) :=
            std_logic_vector(to_unsigned(poly mod (2**m), m));
        variable bit_value : std_logic;
    begin
        for k in 0 to 2*m-2 loop
            bit_value := '0';
            for i in 0 to m-1 loop
                if i <= k and k - i < m then
                    bit_value := bit_value xor (x(i) and y(k - i));
                end if;
            end loop;
            wide(k) := bit_value;
        end loop;
        for k in 2*m-2 downto m loop
            if wide(k) = '1' then
                wide(k) := '0';
                for i in 0 to m-1 loop
                    wide(k - m + i) := wide(k - m + i) xor low(i);
                end loop;
            end if;
        end loop;
        return wide(m-1 downto 0);
    end function;

    signal a : std_logic_vector(7 downto 0);
    signal b : std_logic_vector(7 downto 0);
begin
    process (clk)
    begin
        if rising_edge(clk) then
            if rst = '1' then
                a <= std_logic_vector(to_unsigned(seed mod 256, 8));
                b <= std_logic_vector(to_unsigned((seed * 7 + 3) mod 256, 8));
            else
                a <= std_logic_vector(unsigned(a) + 29);
                b <= std_logic_vector(unsigned(b) + 113);
            end if;
        end if;
    end process;

    product <= field_multiply(a, b, 8, 16#11D#);
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity kernel_image_programs is
end entity;

architecture tb of kernel_image_programs is
    type products_t is array (0 to 5) of std_logic_vector(7 downto 0);
    signal clk : std_logic := '0';
    signal rst : std_logic := '1';
    signal products : products_t;
begin
    clk <= not clk after 5 ns when now < 400 ns;

    lanes : for lane in 0 to 5 generate
        unit : entity work.kernel_image_programs_lane
            generic map (seed => 11 + 17 * lane)
            port map (clk => clk, rst => rst, product => products(lane));
    end generate;

    process
        variable sum : natural := 0;
    begin
        wait until rising_edge(clk);
        wait until rising_edge(clk);
        rst <= '0';
        for cycle in 0 to 30 loop
            wait until falling_edge(clk);
            for lane in 0 to 5 loop
                sum := (sum * 3 + to_integer(unsigned(products(lane)))) mod 1000003;
            end loop;
            if cycle mod 10 = 0 then
                report "cycle " & integer'image(cycle) & " lane0 "
                    & integer'image(to_integer(unsigned(products(0))))
                    & " lane5 " & integer'image(to_integer(unsigned(products(5))));
            end if;
        end loop;
        report "checksum " & integer'image(sum);
        wait;
    end process;
end architecture;
