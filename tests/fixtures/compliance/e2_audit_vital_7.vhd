-- fsim: top=e2_audit_vital_7(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.4: VitalMUX with Data longer than 2**dSelect'length (body 20744-20760: msb = 2**length,
-- the last branch copies DataAlias(msb downto 1), i.e. the msb rightmost elements; the leftmost excess elements are
-- ignored). Select value k picks the k-th element from the right.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_7 is
end entity;

architecture t of e2_audit_vital_7 is
begin
  process
    variable ok : boolean := true;
    variable r : std_ulogic;
    variable d8 : std_logic_vector(7 downto 0) := "00010000";
  begin
    r := VitalMUX("100000000", "000");   -- 9 data elements, 3 select bits: only the low 8 elements: element 0 = '0'
    assert r = '0' report "vital-mux-long: 9 elements sel 000 got " & std_ulogic'image(r) & " expected '0'" severity error;
    ok := ok and r = '0';
    r := VitalMUX(d8, "00");             -- 8 elements, 2 select bits: the low 4 elements "0000" -> '0'
    assert r = '0' report "vital-mux-long: 8 elements sel 00 got " & std_ulogic'image(r) severity error;
    ok := ok and r = '0';
    r := VitalMUX("110000", "11");       -- 6 elements, 2 select bits: low 4 elements "0000" ; sel 11 -> element 3 = '0'
    assert r = '0' report "vital-mux-long: 6 elements sel 11 got " & std_ulogic'image(r) severity error;
    ok := ok and r = '0';
    r := VitalMUX("011111", "11");       -- low 4 elements "1111"; sel 11 -> '1'
    assert r = '1' report "vital-mux-long: 6 elements sel 11 got " & std_ulogic'image(r) & " expected '1'" severity error;
    ok := ok and r = '1';
    assert ok report "vital-mux-long: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
