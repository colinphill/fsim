-- fsim: top=e8_interface_predefined_operations(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.6.2, 6.5.7.1, 9.2.3, 16.3: the actual of a formal
-- generic function may be a predefined operation, which has no
-- declaration: STD.STANDARD's RISING_EDGE and FALLING_EDGE of BIT and
-- BOOLEAN, the relational operators of INTEGER, and the implicitly
-- declared "=" and "<" of an enumeration type the design declares. A call
-- of the formal applies that operation, and its BOOLEAN result is a value
-- like any other (an operand of BOOLEAN'IMAGE). The operation is the one
-- the generic map analysis bound, never re-read from the actual's
-- spelling. Values verified on Vivado xsim 2025.2.1.
package e8_iface_types is
    type color is (red, green, blue);
end package;

use work.e8_iface_types.all;

entity e8_iface_det is
    generic (function edge (signal s : bit) return boolean;
             function bedge (signal s : boolean) return boolean;
             function eq (a, b : integer) return boolean;
             function lt (a, b : integer) return boolean;
             function ceq (a, b : color) return boolean;
             function clt (a, b : color) return boolean);
    port (clk : in bit; b : in boolean; cnt : out integer; bcnt : out integer;
          rel : out bit_vector(1 to 4); ilen : out integer);
end entity;

architecture rtl of e8_iface_det is
begin
    process (clk)
        variable n : integer := 0;
    begin
        if edge(clk) then
            n := n + 1;
        end if;
        cnt <= n;
    end process;

    process (b)
        variable n : integer := 0;
    begin
        if bedge(b) then
            n := n + 1;
        end if;
        bcnt <= n;
    end process;

    process
        function to_bit (v : boolean) return bit is
        begin
            if v then
                return '1';
            end if;
            return '0';
        end function;
    begin
        rel <= to_bit(eq(3, 3)) & to_bit(lt(4, 3)) & to_bit(ceq(green, green))
            & to_bit(clt(blue, red));
        -- "true" has 4 characters, "false" 5.
        ilen <= boolean'image(eq(3, 3))'length;
        wait;
    end process;
end architecture;

use work.e8_iface_types.all;

entity e8_interface_predefined_operations is
end entity;

architecture test of e8_interface_predefined_operations is
    signal clk : bit := '0';
    signal b : boolean := false;
    signal r1, f1, r2, f2 : integer;
    signal rel1, rel2 : bit_vector(1 to 4);
    signal ilen1, ilen2 : integer;
begin
    u1 : entity work.e8_iface_det
        generic map (edge => rising_edge, bedge => falling_edge, eq => "=",
                     lt => "<", ceq => "=", clt => "<")
        port map (clk, b, r1, f2, rel1, ilen1);
    u2 : entity work.e8_iface_det
        generic map (edge => falling_edge, bedge => rising_edge, eq => "/=",
                     lt => ">", ceq => "/=", clt => ">")
        port map (clk, b, f1, r2, rel2, ilen2);

    clk <= '1' after 1 ns, '0' after 2 ns, '1' after 3 ns, '0' after 4 ns,
           '1' after 5 ns;
    b <= true after 1 ns, false after 2 ns;

    process
    begin
        wait for 10 ns;
        report "rise=" & integer'image(r1) & " fall=" & integer'image(f1)
            & " brise=" & integer'image(r2) & " bfall=" & integer'image(f2)
            & " rel1=" & to_string(rel1) & " rel2=" & to_string(rel2)
            & " ilen1=" & integer'image(ilen1) & " ilen2=" & integer'image(ilen2);
        assert r1 = 3 report "RISING_EDGE of BIT" severity failure;
        assert f1 = 2 report "FALLING_EDGE of BIT" severity failure;
        assert r2 = 1 report "RISING_EDGE of BOOLEAN" severity failure;
        assert f2 = 1 report "FALLING_EDGE of BOOLEAN" severity failure;
        assert rel1 = "1010" report "relations of u1" severity failure;
        assert rel2 = "0101" report "relations of u2" severity failure;
        assert ilen1 = 4 and ilen2 = 5
            report "BOOLEAN'IMAGE of an interface relation" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
