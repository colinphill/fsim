-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4.3, 5.3.3, 6.5.2: an extended identifier is distinct
-- from every basic identifier, so f, \f\ and \F\ are three record elements
-- and three mode view elements (no duplicate declaration), and each
-- selected name and element-name choice below names one of them. Vivado
-- xsim 2025.2.1 analyzes this source.
-- Expected: OK.
-- fsim-standard: 2019
package t61_pkg is
  type rec is record
    f : integer;
    \f\ : integer;
    \F\ : integer;
  end record;
  view rec_v of rec is
    f : in;
    \f\ : out;
    \F\ : in;
  end view;
end package;

use work.t61_pkg.all;
entity t61 is
end entity;
architecture rtl of t61 is
  signal r : rec := (f => 1, \f\ => 2, \F\ => 3);
  signal s : integer;
begin
  s <= r.f + r.\f\ + r.\F\;
end architecture;
