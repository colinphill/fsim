-- fsim: top=m45_extended_identifier_deferred_constant(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4, 4.8: the deferred constant c and the constant \c\
-- are different identifiers; the body's constant c is the full declaration
-- of c, not a redeclaration of \c\ (F-K-V162: the package checks paired
-- declarations by the decoded name). Verified on Vivado xsim 2025.2.1:
-- c=2 ec=4, PASS.
package m45_extended_identifier_deferred_constant_p is
  constant c : integer;
  constant \c\ : integer := 4;
end package;

package body m45_extended_identifier_deferred_constant_p is
  constant c : integer := 2;
end package body;

use work.m45_extended_identifier_deferred_constant_p.all;

entity m45_extended_identifier_deferred_constant is
end entity;

architecture a of m45_extended_identifier_deferred_constant is
begin
  process
  begin
    assert c = 2 report "c = " & integer'image(c) severity failure;
    assert \c\ = 4 report "\c\ = " & integer'image(\c\) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
