-- fsim: top=e2_audit_float_10(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): native to_real of
-- a special value against the package body (float_generic_pkg-body.vhdl :3578-3628).
-- One case per fixture: a native result outside REAL ends the simulation.
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_10 is
end entity e2_audit_float_10;

architecture t of e2_audit_float_10 is
begin
  process
    variable ok : boolean := true;
    variable x, y, z, m : float32;
    variable r  : real;
    variable i  : integer;
    variable bl : boolean;
    variable u  : std_ulogic;
    variable b  : std_ulogic_vector(31 downto 0);
  begin
    -- to_real -inf
    -- neg_inf -> REAL'low (:3598-3599)
    x := x"FF800000";
    r := to_real(x);
    assert r = real'low report "float10: to_real -inf got " & real'image(r) severity error;
    ok := ok and r = real'low;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
