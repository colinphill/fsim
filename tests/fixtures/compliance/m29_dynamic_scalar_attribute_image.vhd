-- fsim: top=m29_dynamic_scalar_attribute_image(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.2.1, 14.4.2.2, 16.2.2: an integer subtype declared with
-- a range of variables has the bounds the elaboration of its declaration
-- computes. 'LOW, 'HIGH, 'LEFT and 'RIGHT of it, and 'POS of such a value,
-- are INTEGER values like any other: operands of INTEGER'IMAGE, of the
-- subtype's own 'IMAGE, of TO_STRING, of an arithmetic operator and of a
-- conversion to INTEGER. Values verified on Vivado xsim 2025.2.1.
entity m29_dynamic_scalar_attribute_image is
end entity;

architecture test of m29_dynamic_scalar_attribute_image is
begin
    process
        variable lo : integer := 5;
        variable hi : integer := 9;
        subtype ds is integer range lo to hi;
        subtype dd is integer range hi downto lo;
    begin
        report "ds'low=" & integer'image(ds'low) & " ds'high=" & integer'image(ds'high)
            & " dd'low=" & integer'image(dd'low) & " dd'left=" & integer'image(dd'left)
            & " dd'right=" & integer'image(dd'right);
        assert integer'image(ds'low) = "5" report "ds'low" severity failure;
        assert integer'image(ds'high) = "9" report "ds'high" severity failure;
        assert integer'image(dd'low) = "5" report "dd'low" severity failure;
        assert integer'image(dd'left) = "9" report "dd'left" severity failure;
        assert integer'image(dd'right) = "5" report "dd'right" severity failure;
        assert ds'image(ds'low) = "5" report "ds'image" severity failure;
        assert to_string(ds'high) = "9" report "to_string" severity failure;
        assert integer'image(ds'low + 0) = "5" report "ds'low + 0" severity failure;
        assert integer'image(integer(ds'high)) = "9" report "integer(ds'high)" severity failure;
        assert integer'image(ds'pos(ds'high)) = "9" report "ds'pos" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
