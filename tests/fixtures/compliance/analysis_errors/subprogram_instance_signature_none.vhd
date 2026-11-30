-- fsim-expect: FSIM-VHDL-NAME-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.4, 4.5.3: the signature of a subprogram instantiation
-- matches neither overloaded uninstantiated subprogram the name denotes
-- (no profile has a REAL parameter), so the instantiation names none.
-- Vivado xsim 2025.2.1 rejects it too (VRFC 10-8605: 0 possible matching
-- identifiers).
package templates is
  function scaled generic (factor : integer := 2) parameter (x : integer) return integer;
  function scaled generic (factor : integer := 2) parameter (x : bit) return integer;
end package;

package body templates is
  function scaled generic (factor : integer := 2) parameter (x : integer) return integer is
  begin
    return x * factor;
  end function;

  function scaled generic (factor : integer := 2) parameter (x : bit) return integer is
  begin
    return factor;
  end function;
end package body;

use work.templates.scaled;

entity subprogram_instance_signature_none is
end entity;

architecture a of subprogram_instance_signature_none is
  function scaled_r is new scaled [real return integer] generic map (factor => 4);
begin
end architecture;
