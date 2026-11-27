-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.6: only abstract numeric types and array types are
-- closely related to other types; two record types are not (record types
-- become closely related in IEEE 1076-2019 9.3.6). Vivado xsim 2025.2.1
-- rejects the conversion (VRFC 10-3167).
entity vhdl_record_conversion_2008_20261126 is
end entity;

architecture a of vhdl_record_conversion_2008_20261126 is
    type r1 is record
        a : integer;
        b : bit;
    end record;
    type r2 is record
        a : integer;
        b : bit;
    end record;
begin
    process
        variable x : r1 := (a => 1, b => '1');
        variable y : r2;
    begin
        y := r2(x);
        wait;
    end process;
end architecture;
