-- fsim: top=vhdl_elaboration_shared_variable_read_1993(test) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 12.3: the value of an object a primary of an expression
-- evaluated during the elaboration of a declarative item denotes must be
-- defined when it is read; VHDL-1993 has no rule against a shared variable
-- there (VHDL-2000 12.3 added one), and the variable declared and elaborated
-- earlier in the same declarative part has its initial value. Expected
-- values from the LRM; also run on Vivado xsim 2025.2.1 (prints PASS).
entity vhdl_elaboration_shared_variable_read_1993 is
end entity;

architecture test of vhdl_elaboration_shared_variable_read_1993 is
    shared variable sv : integer := 4;
    constant c : integer := sv + 1;
begin
    process
    begin
        assert c = 5 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
