-- fsim: top=q02b_type_mark(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 6.3, 8.3: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): extended type marks, selected through a package. Gate BE H6 LRM-risk probe q02b_type_mark. Vivado xsim 2025.2.1 passes.
package \Pk.x\ is
  type t is range 0 to 9;
  type \T.y\ is range 0 to 3;
end package;
use work.\Pk.x\.all;
entity q02b_type_mark is end entity;
architecture t of q02b_type_mark is
  signal a : work.\Pk.x\.t := 5;
  signal b : \T.y\ := 2;
  signal c : work.\Pk.x\.\T.y\ := 3;
begin
  process begin wait for 1 ns; if a = 5 and b = 2 and c = 3 and \T.y\'high = 3 then report "PASS"; else report "FAIL"; end if; wait; end process;
end architecture;
