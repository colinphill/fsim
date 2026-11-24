-- fsim: top=k3_protected_variable_alias(test) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.6.2, 4.2.2: an object alias of a protected shared
-- variable denotes that variable; a method selected from the alias
-- (`qa.bump`, `qa.get`) is the method of the variable the alias denotes.
entity k3_protected_variable_alias is
end entity;

architecture test of k3_protected_variable_alias is
    type counter_t is protected
        procedure bump;
        impure function get return natural;
    end protected;

    type counter_t is protected body
        variable count : natural := 0;
        procedure bump is
        begin
            count := count + 1;
        end procedure;
        impure function get return natural is
        begin
            return count;
        end function;
    end protected body;

    shared variable q : counter_t;
    alias qa is q;
begin
    p1 : process is
    begin
        q.bump;
        qa.bump;
        assert qa.get = 2 severity failure;
        assert q.get = 2 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
