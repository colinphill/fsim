-- fsim: top=vhdl_access_subtype_index_constraint(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.4.1, 6.3: an index constraint after the type mark of an
-- access type whose designated subtype is an unconstrained array subtype
-- constrains the designated subtype; the allocator creates an object of
-- those bounds. Expected values from the LRM; also run on Vivado xsim
-- 2025.2.1 (prints PASS).
entity vhdl_access_subtype_index_constraint is
end entity;

architecture test of vhdl_access_subtype_index_constraint is
    type ptr is access bit_vector;
    subtype p4 is ptr(3 downto 0);
begin
    process
        variable p : p4;
        variable q : ptr(0 to 1);
    begin
        p := new bit_vector(3 downto 0);
        p.all := "1010";
        q := new bit_vector(0 to 1);
        q.all := "01";
        assert p'length = 4 and p(3) = '1' and p(0) = '0' severity failure;
        assert q'length = 2 and q(1) = '1' severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
