-- SPDX-License-Identifier: Apache-2.0
-- fsim: top=d_object_subtype_attributes(a) std=2019
-- Subtype attributes of an object prefix (IEEE 1076-2019 16.2.2, 16.2.3):
-- O'SUBTYPE is the object's fully constrained subtype (an unconstrained
-- formal takes the actual's range); O'INDEX is the index subtype
-- constrained by the object's range; O'ELEMENT the element subtype; a
-- selected record element prefix denotes the element's subtype (8.3).
library ieee;
use ieee.std_logic_1164.all;

entity d_object_subtype_attributes is
end entity;

architecture a of d_object_subtype_attributes is
    type pair is record
        tag : bit;
        data : std_logic_vector(5 downto 2);
    end record;

    -- An unconstrained formal: x'subtype and x'index take the actual's range.
    function reversed (x : integer_vector) return integer_vector is
        subtype idx is x'index;
        variable result : x'subtype;
        variable j : idx := x'right;
    begin
        for i in x'range loop
            result(j) := x(i);
            if j /= x'left then
                if x'ascending then
                    j := idx'pred(j);
                else
                    j := idx'succ(j);
                end if;
            end if;
        end loop;
        return result;
    end function;
begin
    process
        variable v : std_logic_vector(3 downto 0) := "1010";
        subtype vi is v'index;
        variable k : vi := 1;
        variable w : integer_vector(1 to 3) := (4, 5, 6);
        subtype wi is w'index;
        variable m : wi := 2;
        variable e : v'element := 'H';
        variable c : v'subtype := v;
        variable p : pair := ('1', "0110");
        variable d : p.data'subtype := p.data;
        constant q : integer_vector(4 to 6) := (7, 8, 9);
        variable s : q'subtype;
    begin
        assert v(k) = '1' report "v(k)" severity failure;
        assert w(m) = 5 report "w(m)" severity failure;
        assert vi'low = 0 and vi'high = 3 report "v'index range" severity failure;
        assert wi'low = 1 and wi'high = 3 report "w'index range" severity failure;
        assert e = 'H' report "v'element" severity failure;
        assert c'left = 3 and c'right = 0 and c = "1010" report "v'subtype" severity failure;
        assert d'left = 5 and d'right = 2 and d = "0110" report "p.data'subtype" severity failure;
        s := reversed(q);
        assert s'left = 4 and s'right = 6 report "reversed range" severity failure;
        assert s = (9, 8, 7) report "reversed" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
