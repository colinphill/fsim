-- fsim: top=q06_pkg_inst(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 4.9: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): a package instantiation `is new work.\Gp.x\`. Gate BE H6 LRM-risk probe q06_pkg_inst. Vivado xsim 2025.2.1 passes.
package \Gp.x\ is
  generic (n : integer);
  constant k : integer := n * 2;
end package;
package \P.i\ is new work.\Gp.x\ generic map (n => 4);
entity q06_pkg_inst is end entity;
architecture t of q06_pkg_inst is
begin
  process begin if work.\P.i\.k = 8 then report "PASS"; else report "FAIL"; end if; wait; end process;
end architecture;
