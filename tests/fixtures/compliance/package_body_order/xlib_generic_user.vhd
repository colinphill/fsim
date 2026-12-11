-- SPDX-License-Identifier: Apache-2.0
-- Instantiates pbo_lib.pbo_gen in another library (IEEE 1076-2019 4.9).
library pbo_lib;
package pbo_xlib_inst is new pbo_lib.pbo_gen generic map (n => 3);

use work.pbo_xlib_inst.all;
entity pbo_xlib_generic_user is end entity;
architecture a of pbo_xlib_generic_user is
begin
  process begin report "scaled=" & integer'image(scaled); wait; end process;
end architecture;
