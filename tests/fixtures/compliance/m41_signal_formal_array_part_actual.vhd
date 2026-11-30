-- fsim: top=m41_signal_formal_array_part_actual(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.3, 4.2.2.2, 8.5: a slice or an array record element
-- of a signal is a signal actual for a signal-class formal of a function or
-- a procedure; an unconstrained formal takes the actual's index range, and
-- the subprogram reads the part's elements, range and attributes.
-- Values verified on Vivado xsim 2025.2.1.
entity m41_signal_formal_array_part_actual is
end entity;

architecture test of m41_signal_formal_array_part_actual is
    type rec is record
        v : bit_vector(3 downto 0);
        b : bit;
    end record;
    signal s : bit_vector(7 downto 0) := x"A5";
    signal r : rec := ("1100", '1');

    function cnt(signal x : bit_vector) return integer is
        variable c : integer := 0;
    begin
        for i in x'range loop
            if x(i) = '1' then
                c := c + 1;
            end if;
        end loop;
        return c;
    end function;

    procedure count(signal x : bit_vector; variable c : out integer;
                    variable left : out integer) is
        variable k : integer := 0;
    begin
        for i in x'range loop
            if x(i) = '1' then
                k := k + 1;
            end if;
        end loop;
        c := k;
        left := x'left;
    end procedure;
begin
    process
        variable c1, c2, c3, l1, l2, l3 : integer;
    begin
        wait for 1 ns;
        assert cnt(s(7 downto 4)) = 2 report "function slice" severity failure;
        assert cnt(s) = 4 report "function whole" severity failure;
        assert cnt(r.v) = 2 report "function record element" severity failure;
        count(s(7 downto 4), c1, l1);
        count(s, c2, l2);
        count(r.v, c3, l3);
        assert c1 = 2 and l1 = 7 report "procedure slice" severity failure;
        assert c2 = 4 and l2 = 7 report "procedure whole" severity failure;
        assert c3 = 2 and l3 = 3 report "procedure record element" severity failure;
        s <= x"0F";
        wait for 0 ns;
        count(s(3 downto 0), c1, l1);
        assert c1 = 4 and l1 = 3 report "procedure low slice" severity failure;
        report "S " & integer'image(cnt(s(3 downto 0))) & " " & integer'image(c3)
            & " " & integer'image(l3);
        report "PASS";
        wait;
    end process;
end architecture;
