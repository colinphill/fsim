-- fsim: top=e7_logical_scalar_constant_bounds(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.2.2, 5.2.2.1, 16.2.3, 9.4: the predefined logical
-- operators of BOOLEAN and BIT yield FALSE/'0' or TRUE/'1', whose positions
-- are 0 and 1; a constant computed with them is static, so a range bound,
-- an array length and a generate condition take its value (xnor of two
-- equal values is TRUE, position 1). Values verified on Vivado xsim
-- 2025.2.1.
entity e7_logical_scalar_constant_bounds is
end entity;

architecture test of e7_logical_scalar_constant_bounds is
    constant xnor_tt : integer := boolean'pos(true xnor true);
    constant xnor_tf : integer := boolean'pos(true xnor false);
    constant xor_tt : integer := boolean'pos(true xor true);
    constant nand_tt : integer := boolean'pos(true nand true);
    constant nor_ff : integer := boolean'pos(false nor false);
    constant and_tf : integer := boolean'pos(true and false);
    constant or_tf : integer := boolean'pos(true or false);
    constant not_f : integer := boolean'pos(not false);
    constant bxnor_00 : integer := bit'pos('0' xnor '0');
    constant bxnor_10 : integer := bit'pos('1' xnor '0');
    constant bnand_11 : integer := bit'pos('1' nand '1');
    signal v_xnor : bit_vector(1 to boolean'pos(true xnor true) + 1);
    signal v_bxnor : bit_vector(1 to bit'pos('0' xnor '0') + 1);
    signal v_nor : bit_vector(1 to boolean'pos(false nor false) + 1);
    signal generated : boolean := false;
begin
    g : if boolean'pos(true xnor true) = 1 generate
        generated <= true;
    end generate;

    process
    begin
        wait for 1 ns;
        report "xnor_tt=" & integer'image(xnor_tt) & " xnor_tf=" & integer'image(xnor_tf)
            & " xor_tt=" & integer'image(xor_tt) & " nand_tt=" & integer'image(nand_tt)
            & " nor_ff=" & integer'image(nor_ff) & " and_tf=" & integer'image(and_tf)
            & " or_tf=" & integer'image(or_tf) & " not_f=" & integer'image(not_f);
        report "bxnor_00=" & integer'image(bxnor_00) & " bxnor_10=" & integer'image(bxnor_10)
            & " bnand_11=" & integer'image(bnand_11)
            & " len_xnor=" & integer'image(v_xnor'length)
            & " len_bxnor=" & integer'image(v_bxnor'length)
            & " len_nor=" & integer'image(v_nor'length)
            & " generated=" & boolean'image(generated);
        assert xnor_tt = 1 and xnor_tf = 0 and xor_tt = 0 and nand_tt = 0
            and nor_ff = 1 and and_tf = 0 and or_tf = 1 and not_f = 1
            report "boolean logical constant" severity failure;
        assert bxnor_00 = 1 and bxnor_10 = 0 and bnand_11 = 0
            report "bit logical constant" severity failure;
        assert v_xnor'length = 2 and v_bxnor'length = 2 and v_nor'length = 2
            report "logical bound" severity failure;
        assert generated report "logical generate condition" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
