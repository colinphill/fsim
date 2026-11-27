-- fsim: top=e7_operators_2008(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.2.2, 9.2.3, 9.2.4, 9.2.9: the operators VHDL-2008 added
-- or extended, with constant and signal operands: the matching relational
-- operators ?= ?/= ?< ?<= ?> ?>= on BIT, STD_ULOGIC and their vectors, the
-- condition operator ?? (explicit, and implicit in a condition), the unary
-- logical reduction operators on BIT_VECTOR, BOOLEAN_VECTOR and
-- STD_ULOGIC_VECTOR, and the shift and rotate operators on BIT_VECTOR and
-- BOOLEAN_VECTOR. Values verified on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;

entity e7_operators_2008 is
end entity;

architecture test of e7_operators_2008 is
    constant cb : bit_vector(3 downto 0) := "1011";
    constant cv : boolean_vector(0 to 3) := (true, false, false, true);
    constant k_match : bit := '0' ?< '1';
    constant k_and : bit := and cb;
    constant k_xor : boolean := xor cv;
    constant k_sll : bit_vector(3 downto 0) := cb sll 1;
    constant k_sra : bit_vector(3 downto 0) := cb sra 1;
    constant k_rol : boolean_vector(0 to 3) := cv rol 1;
    constant k_cond : boolean := ?? bit'('1');
    signal sb : bit_vector(3 downto 0) := "1011";
    signal sv : boolean_vector(0 to 3) := (true, false, false, true);
    signal su : std_ulogic_vector(3 downto 0) := "1H0L";
    signal s1 : std_ulogic := 'H';
    signal sx : std_ulogic := 'X';
    signal sbit : bit := '1';
begin
    process
        variable hits : natural := 0;
    begin
        wait for 1 ns;
        -- Matching relational operators on BIT (9.2.3).
        assert ('1' ?= sbit) = '1' report "bit ?=" severity failure;
        assert ('0' ?/= sbit) = '1' report "bit ?/=" severity failure;
        assert ('0' ?< sbit) = '1' report "bit ?<" severity failure;
        assert (sbit ?<= '1') = '1' report "bit ?<=" severity failure;
        assert (sbit ?> '0') = '1' report "bit ?>" severity failure;
        assert ('0' ?>= sbit) = '0' report "bit ?>=" severity failure;
        assert k_match = '1' report "constant bit ?<" severity failure;
        -- On STD_ULOGIC: H matches 1, '-' matches anything, X gives X.
        assert (s1 ?= '1') = '1' report "std_ulogic H ?= 1" severity failure;
        assert ('0' ?= '-') = '1' report "std_ulogic 0 ?= -" severity failure;
        assert (sx ?= '1') = 'X' report "std_ulogic X ?= 1" severity failure;
        assert ('L' ?< s1) = '1' report "std_ulogic L ?< H" severity failure;
        assert (s1 ?/= '0') = '1' report "std_ulogic H ?/= 0" severity failure;
        -- On vectors (?= and ?/= only).
        assert (su ?= "1100") = '1' report "vector ?=" severity failure;
        assert (su ?/= "1100") = '0' report "vector ?/=" severity failure;
        assert (su ?= "1101") = '0' report "vector ?= mismatch" severity failure;
        assert (sb ?= "1011") = '1' report "bit_vector ?=" severity failure;
        -- The condition operator, explicit and implicit (9.2.9).
        assert k_cond report "constant ?? '1'" severity failure;
        assert ?? s1 report "?? H" severity failure;
        assert not (?? sx) report "?? X" severity failure;
        assert not (?? bit'('0')) report "?? '0'" severity failure;
        if s1 then
            hits := hits + 1;
        end if;
        if sbit then
            hits := hits + 1;
        end if;
        assert hits = 2 report "implicit ?? in a condition" severity failure;
        -- Unary logical reduction operators (9.2.2).
        assert k_and = '0' report "constant and reduction" severity failure;
        assert (or sb) = '1' report "or reduction" severity failure;
        assert (xor sb) = '1' report "xor reduction" severity failure;
        assert (nand sb) = '1' report "nand reduction" severity failure;
        assert (nor sb) = '0' report "nor reduction" severity failure;
        assert (xnor sb) = '0' report "xnor reduction" severity failure;
        assert not k_xor report "constant boolean xor reduction" severity failure;
        assert (and sv) = false report "boolean and reduction" severity failure;
        assert (or sv) = true report "boolean or reduction" severity failure;
        assert (xnor sv) = true report "boolean xnor reduction" severity failure;
        assert (and su) = '0' report "std_ulogic and reduction" severity failure;
        assert (or su) = '1' report "std_ulogic or reduction" severity failure;
        assert (xor su) = '0' report "std_ulogic xor reduction" severity failure;
        -- Shift and rotate operators (9.2.4).
        assert k_sll = "0110" report "constant sll" severity failure;
        assert k_sra = "1101" report "constant sra" severity failure;
        assert (sb sll 1) = "0110" report "sll" severity failure;
        assert (sb srl 1) = "0101" report "srl" severity failure;
        assert (sb sla 1) = "0111" report "sla" severity failure;
        assert (sb sra 1) = "1101" report "sra" severity failure;
        assert (sb rol 1) = "0111" report "rol" severity failure;
        assert (sb ror 1) = "1101" report "ror" severity failure;
        assert (sb sll -1) = "0101" report "sll by -1" severity failure;
        assert k_rol = (false, false, true, true) report "constant boolean rol" severity failure;
        assert (sv sll 1) = (false, false, true, false) report "boolean sll" severity failure;
        assert (sv srl 1) = (false, true, false, false) report "boolean srl" severity failure;
        assert (sv sla 1) = (false, false, true, true) report "boolean sla" severity failure;
        assert (sv sra 1) = (true, true, false, false) report "boolean sra" severity failure;
        assert (sv ror 1) = (true, true, false, false) report "boolean ror" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
