-- fsim-expect: FSIM-VHDL-SEM-109 std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.2, 12.3: the mode view name of a view-based interface
-- denotes a mode view visible at the interface; PRODUCER is declared in
-- package MODE_VIEW_NOT_VISIBLE_PACK, which no use clause makes visible.
package mode_view_not_visible_pack is
  type lane_t is record
    valid : bit;
    ready : bit;
  end record;
  view producer of lane_t is
    valid : out;
    ready : in;
  end view;
end package;

entity mode_view_not_visible is
  port (b : view producer);
end entity;
