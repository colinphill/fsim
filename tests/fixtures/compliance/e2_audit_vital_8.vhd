-- fsim: top=e2_audit_vital_8(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.4: the function results of VitalDECODER2/4/8/VitalDECODER (body 20772-20862) are ordinary
-- std_logic_vector values (declared return types std_logic_vector2/4/8 and std_logic_vector), usable as the actual of a
-- formal of unconstrained type std_logic_vector. VitalDECODER of a null Data returns "X" (20862).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_8 is
end entity;

architecture t of e2_audit_vital_8 is
begin
  process
    variable ok : boolean := true;
    constant nullv : std_logic_vector(1 to 0) := (others => '0');
    variable v3 : std_logic_vector(2 downto 0) := "101";
    function len(x : std_logic_vector) return integer is begin return x'length; end function;
  begin
    ok := ok and len(VitalDECODER2('1', '1')) = 2;         -- 20777: returns std_logic_vector2
    assert len(VitalDECODER2('1', '1')) = 2 report "vital-decoder: DECODER2 length" severity error;
    ok := ok and len(VitalDECODER4("10", '1')) = 4;
    assert len(VitalDECODER4("10", '1')) = 4 report "vital-decoder: DECODER4 length" severity error;
    ok := ok and len(VitalDECODER8(v3, '1')) = 8;
    assert len(VitalDECODER8(v3, '1')) = 8 report "vital-decoder: DECODER8 length" severity error;
    ok := ok and len(VitalDECODER(v3, '1')) = 8;           -- 20855-20856: length 3 -> DECODER8
    assert len(VitalDECODER(v3, '1')) = 8 report "vital-decoder: DECODER length 3" severity error;
    ok := ok and len(VitalDECODER(nullv, '1')) = 1;        -- 20862: ELSE RETURN "X"
    assert len(VitalDECODER(nullv, '1')) = 1 report "vital-decoder: DECODER null data length" severity error;
    assert ok report "vital-decoder: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
