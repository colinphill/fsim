-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.6.3: the signature of a subprogram alias shall match the
-- parameter and result type profile of exactly one explicit subprogram its
-- name denotes; no PICK takes a REAL.
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2008
package t49_pkg is
  function pick(x : integer) return integer;
  function pick(x : boolean) return integer;
end package;
use work.t49_pkg.all;
entity t49 is
end entity;
architecture a of t49 is
  alias pick_real is pick [real return integer];
begin
end architecture;
