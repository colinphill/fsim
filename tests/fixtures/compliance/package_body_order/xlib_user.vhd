-- SPDX-License-Identifier: Apache-2.0
-- pbo_pkg compiled into library pbo_lib: the user, in another library,
-- depends on the package declaration only (IEEE 1076-2019 13.5); the body's
-- declarations are visible only inside the body (4.8, 12.2). Legal only with
-- body_new (width = 8).
library pbo_lib;
use pbo_lib.pbo_pkg.all;
entity pbo_xlib_user is end entity;
architecture a of pbo_xlib_user is
  signal s : bit_vector(width - 1 downto 0) := x"AB";
begin
  process begin
    report "width=" & integer'image(s'length) & " sel=" & integer'image(sel);
    wait;
  end process;
end architecture;
