-- fsim: top=k4_box_default_local_hides_use(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A box default (6.5.6.2) of a package instantiation in an architecture
-- declarative part sees the architecture's own f, which hides the f that
-- the use clause makes potentially visible (12.3, 12.4 a): the lookup
-- runs after the local candidate's profile is resolved.
package k4_hide_pu is
  function f (x : integer) return integer;
end package;
package body k4_hide_pu is
  function f (x : integer) return integer is begin return x + 10; end function;
end package body;
package k4_hide_gq is
  generic (function f (x : integer) return integer is <>);
  function g return integer;
end package;
package body k4_hide_gq is
  function g return integer is begin return f(1); end function;
end package body;
use work.k4_hide_pu.all;
entity k4_box_default_local_hides_use is end entity;
architecture a of k4_box_default_local_hides_use is
  function f (x : integer) return integer is begin return x + 100; end function;
  package qi is new work.k4_hide_gq;
begin
  process begin
    assert qi.g = 101 severity failure;
    report "PASS"; wait;
  end process;
end architecture;
