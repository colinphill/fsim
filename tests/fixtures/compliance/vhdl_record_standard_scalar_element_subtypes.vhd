-- fsim: top=vhdl_record_standard_scalar_element_subtypes std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.2.2, 5.2.5, 5.3.3, 16.2.2, 16.2.3: a record element of
-- type REAL or of the STANDARD enumeration SEVERITY_LEVEL has that scalar
-- subtype (no index range); its 'SUBTYPE has the bounds of the type, so
-- R.X'SUBTYPE'HIGH = REAL'HIGH and R.S'SUBTYPE'HIGH = FAILURE. Vivado xsim
-- 2025.2.1 prints the same reports.
package vhdl_record_standard_scalar_element_subtypes_pkg is
    type rec is record
        x : real;
        s : severity_level;
    end record;
end package;

use work.vhdl_record_standard_scalar_element_subtypes_pkg.all;

entity vhdl_record_standard_scalar_element_subtypes is
end entity;

architecture test of vhdl_record_standard_scalar_element_subtypes is
begin
    process
        variable r : rec := (2.5, warning);
        variable y : r.x'subtype;
        variable z : r.s'subtype;
    begin
        y := r.x * 3.0;
        z := r.s;
        report "y = " & real'image(y) & ", z = " & severity_level'image(z);
        report "r.s'subtype'high = " & severity_level'image(r.s'subtype'high);
        report "r.s'subtype'low = " & severity_level'image(r.s'subtype'low);
        assert r.x'subtype'high = real'high severity failure;
        assert r.x'subtype'low = real'low severity failure;
        assert r.s'subtype'high = failure severity failure;
        assert y = 7.5 and z = warning severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
