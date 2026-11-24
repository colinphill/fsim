-- fsim-expect: FSIM-VHDL-SEM-110 std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.2: each element designator of a mode view denotes an
-- element of the view's record type; `redy` is none of lane_t's, though a
-- declaration of that name is visible where the view is declared.
package mode_view_designator_not_element is
  type lane_t is record
    valid : bit;
    ready : bit;
  end record;
  constant redy : bit := '0';
  view producer of lane_t is
    valid : out;
    redy : in;
  end view;
end package;
