-- fsim: top=be_vhdl_null_scalar_ranges(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.2.1: a range constraint that defines a null range is
-- compatible with any subtype of its type, so its bounds may lie outside the
-- base subtype (F-K-V31). A loop over a null range runs no iteration
-- (10.10), and 'LOW/'HIGH/'LEFT/'RIGHT/'ASCENDING of a null subtype are its
-- bounds and direction as written (16.2.2). (Vivado xsim 2025.2.1 prints
-- PASS.)
entity be_vhdl_null_scalar_ranges is
end entity;

architecture test of be_vhdl_null_scalar_ranges is
    subtype s1 is natural range -1 downto 0;
    subtype s2 is natural range 5 to -10;
    subtype s3 is bit range '1' to '0';
    subtype s4 is positive range 0 to -1;
    type e is (a, b, c);
    subtype s5 is e range c to a;
    subtype s6 is integer range 10 downto 11;
    type t_null is range 5 to 4;
    type arr is array (s4) of bit;
    constant empty : arr := (others => '0');
begin
    process is
        variable k : integer := 0;
    begin
        for i in s1 loop k := k + 1; end loop;
        for i in s2 loop k := k + 1; end loop;
        for i in s3 loop k := k + 1; end loop;
        for i in s4 loop k := k + 1; end loop;
        for i in s5 loop k := k + 1; end loop;
        for i in s6 loop k := k + 1; end loop;
        for i in t_null loop k := k + 1; end loop;
        if k = 0
            and s1'low = 0 and s1'high = -1
            and s2'left = 5 and s2'right = -10 and s2'ascending
            and s3'left = '1' and s3'right = '0'
            and s5'left = c and s5'right = a
            and s6'low = 11 and s6'high = 10 and not s6'ascending
            and empty'length = 0 then
            report "PASS" severity note;
        else
            report "FAIL" severity error;
        end if;
        wait;
    end process;
end architecture;
