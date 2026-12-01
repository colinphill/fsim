// fsim: top=be_sv_packed_struct_member_element
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.2.1, 7.4.1: a member of a packed structure that is itself
// a packed array of structures is selected by index, then by member:
// main.sub_list[1].sub_local is bits [63:32] of sub_list, bits [63:32] of
// main; main.sub_list[0].sub_local bits [31:0]. An element of a packed array
// of structures (pair[1].hi) is selected the same way. Reads and writes of
// each name reach its own bits only. (Vivado xsim 2025.2.1 prints PASS.)
module be_sv_packed_struct_member_element;
  typedef struct packed {
    logic [31:0] sub_local;
  } row_entry_t;
  typedef struct packed {
    logic [31:0] row_local;
    row_entry_t [1:0] sub_list;
  } row_t;
  typedef struct packed {
    logic [3:0] hi;
    logic [3:0] lo;
  } nib_t;
  row_t main;
  nib_t [1:0] pair;
  int failures;
  initial begin
    main = '0;
    main.row_local = 32'hCAFE;
    main.sub_list[0].sub_local = 32'h0ACE;
    main.sub_list[1].sub_local = 32'h0ECA;
    pair = '0;
    pair[1].hi = 4'h9;
    pair[0].lo = 4'h3;
    if (main.sub_list[1].sub_local !== 32'h0ECA) failures++;
    if (main.sub_list[0].sub_local !== 32'h0ACE) failures++;
    if (main !== 96'h0000cafe00000eca00000ace) failures++;
    if (pair[1].hi !== 4'h9 || pair[1].lo !== 4'h0) failures++;
    if (pair !== 16'h9003) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d main=%h pair=%h", failures, main, pair);
  end
endmodule
