-- fsim: top=k4_block_generics(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 11.2, 6.5.6.2, 6.5.7.2: a block's generic map associates
-- actuals with its formal generics: a generic constant, an unclassified
-- generic type with a generic function and a generic constant of that type
-- (6.5.3: inside the block the type is private; its values reach a STRING
-- only through a generic function), and a subtype bounded by a generic.
entity k4_block_generics is
end entity;

architecture a of k4_block_generics is
    function twice (x : integer) return integer is
    begin
        return 2 * x;
    end function;
    function image_of (x : integer) return string is
    begin
        return integer'image(x);
    end function;
begin
    typed : block is
        generic (w : integer := 1; type t; function f (x : t) return t; v : t;
                 function img (x : t) return string);
        generic map (w => 3, t => integer, f => twice, v => 7, img => image_of);
        constant k : t := f(v);
        signal s : integer := w;
    begin
        process
        begin
            wait for 1 ns;
            assert s = 3 report "block generic constant" severity failure;
            assert img(k) = "14"
                report "block generic type and function: " & img(k) severity failure;
            wait;
        end process;
    end block;

    sized : block is
        generic (n : natural);
        generic map (n => 4);
        subtype word is bit_vector(n - 1 downto 0);
        signal q : word := (others => '1');
    begin
        process
        begin
            wait for 1 ns;
            assert q'length = 4 and q = "1111"
                report "block generic subtype" severity failure;
            wait;
        end process;
    end block;

    -- Each check above stops the run with severity failure when it fails.
    done : process
    begin
        wait for 2 ns;
        report "PASS";
        wait;
    end process;
end architecture;
