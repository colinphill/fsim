-- fsim: top=q04_alias(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 6.6: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): aliases of an extended object and of an expanded name ending in an extended package. Gate BE H6 LRM-risk probe q04_alias. Vivado xsim 2025.2.1 passes.
package \Pk.a\ is
  signal s : integer := 5;
  constant k : integer := 6;
end package;
entity q04_alias is end entity;
architecture t of q04_alias is
  signal \S.x\ : integer := 3;
  alias a1 is \S.x\;
  alias a2 is work.\Pk.a\.k;
  alias a3 : integer is work.\Pk.a\.s;
begin
  process begin wait for 1 ns; if a1 = 3 and a2 = 6 and a3 = 5 then report "PASS"; else report "FAIL"; end if; wait; end process;
end architecture;
