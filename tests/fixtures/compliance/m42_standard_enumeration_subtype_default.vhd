-- fsim: top=m42_standard_enumeration_subtype_default(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.3: a scalar object without an initial value starts
-- at T'LEFT of its subtype. A subtype of a STD.STANDARD enumeration type
-- with a range constraint (`bit range '1' to '1'`, `boolean range true to
-- true`, `severity_level range error to failure`, 16.3) starts at the left
-- bound of that range, for variables of processes, functions and
-- procedures and for record elements and array elements of such subtypes.
-- Values verified on Vivado xsim 2025.2.1.
entity m42_standard_enumeration_subtype_default is
end entity;

architecture test of m42_standard_enumeration_subtype_default is
    subtype one is bit range '1' to '1';
    subtype tt is boolean range true to true;
    subtype severe is severity_level range error to failure;
    subtype down_bit is bit range '1' downto '0';
    type rec is record
        f : one;
        g : tt;
        h : severe;
    end record;
    type one_array is array (0 to 1) of one;
    function defaults return string is
        variable fb : one;
        variable fg : tt;
        variable fs : severe;
        variable fr : rec;
    begin
        return bit'image(fb) & boolean'image(fg) & severity_level'image(fs)
            & bit'image(fr.f) & boolean'image(fr.g) & severity_level'image(fr.h);
    end function;
    procedure check_procedure is
        variable pb : one;
        variable pg : tt;
    begin
        assert pb = '1' and pg report "procedure" severity failure;
    end procedure;
begin
    process
        variable vb : one;
        variable vg : tt;
        variable vs : severe;
        variable vd : down_bit;
        variable plain : bit;
        variable plain_boolean : boolean;
        variable vr : rec;
        variable va : one_array;
    begin
        assert vb = '1' report "vb" severity failure;
        assert vg report "vg" severity failure;
        assert vs = error report "vs" severity failure;
        assert vd = '1' report "vd" severity failure;
        assert plain = '0' and not plain_boolean report "plain" severity failure;
        assert vr.f = '1' and vr.g and vr.h = error report "vr" severity failure;
        assert va(0) = '1' and va(1) = '1' report "va" severity failure;
        assert defaults = "'1'trueerror'1'trueerror" report "function" severity failure;
        check_procedure;
        report "D " & bit'image(vb) & boolean'image(vg) & severity_level'image(vs)
            & bit'image(vd) & " " & defaults;
        report "PASS";
        wait;
    end process;
end architecture;
