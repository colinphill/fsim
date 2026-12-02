-- fsim: top=q08_record_ext(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 5.3.3, 8.3: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): extended record element names. Gate BE H6 LRM-risk probe q08_record_ext. Vivado xsim 2025.2.1 passes.
entity q08_record_ext is end entity;
architecture t of q08_record_ext is
  type r is record \E.f\ : integer; g : integer; end record;
  signal s : r := (\E.f\ => 1, g => 2);
  constant \C.k\ : integer := 9;
begin
  process begin wait for 1 ns; if s.\E.f\ = 1 and s.g = 2 and \C.k\ = 9 then report "PASS"; else report "FAIL"; end if; wait; end process;
end architecture;
