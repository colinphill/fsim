-- fsim: top=v12_use_attr_extended(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 7.3: extended entity, component, generic and port
-- names through binding and configuration (gate BE H6 LRM-risk probe
-- v12_use_attr_extended; found E1, the linker split extended names at '.'). Vivado xsim
-- 2025.2.1 passes.
-- use clause through an extended package name; attribute specification on an extended name (12.4, 7.2)
package \p.r\ is constant k : integer := 3; end package;
use work.\p.r\.all;
entity v12_use_attr_extended is end entity;
architecture t of v12_use_attr_extended is
  signal \s.t\ : integer := k;
  attribute w : integer;
  attribute w of \s.t\ : signal is 9;
begin
  process begin
    wait for 1 ns;
    if \s.t\ = 3 and \s.t\'w = 9 then report "PASS"; else report "FAIL" severity error; end if;
    wait;
  end process;
end architecture;
