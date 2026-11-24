-- fsim-expect: FSIM-VHDL-SEM-109 std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.2: the mode view name of a view-based interface
-- denotes a mode view declaration; the visible PRODUCER is a constant.
package mode_view_name_not_view_pack is
  type lane_t is record
    valid : bit;
    ready : bit;
  end record;
  constant producer : bit := '0';
end package;

use work.mode_view_name_not_view_pack.all;
entity mode_view_name_not_view is
  port (b : view producer of lane_t);
end entity;
