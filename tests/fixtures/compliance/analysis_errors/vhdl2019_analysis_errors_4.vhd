-- fsim-expect: FSIM-VHDL-SEM-109 std=2019 lines=7-20
-- fsim-expect: FSIM-VHDL-SEM-109 std=2019 lines=23-39
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 2 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== mode_view_name_not_view ====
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

-- ==== mode_view_not_visible ====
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
