// fsim: top=be_r5_sv_unpacked_struct_packed_member_bits
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.2, 7.2.1, 7.4, 10.4: a member of a packed structure
// member of an unpacked structure element (`a[1].x.y`) selects bits of
// that member; blocking and nonblocking writes and reads leave the rest of
// the element alone (gate BE R5, F-BE-H6-UPKMEM). Vivado xsim 2025.2.1
// prints PASS.
module be_r5_sv_unpacked_struct_packed_member_bits;
  typedef struct packed { logic [3:0] y; logic [3:0] z; } inner_t;
  typedef struct { inner_t x; int k; } outer_t;
  outer_t a [2];
  initial begin
    a[0].x = 8'h00;
    a[1].x = 8'h00;
    a[1].x.y = 4'h5;
    a[1].x.z = 4'ha;
    a[0].k = 7;
    a[0].x.z <= 4'hc;
    a[0].x.y = 4'h3;
    #1;
    if (a[1].x === 8'h5a && a[1].x.y === 4'h5 && a[0].k == 7
        && a[0].x === 8'h3c && a[0].x.z === 4'hc && a[1].k == 0)
      $display("PASS");
    else
      $display("FAIL a1.x=%h a0.x=%h", a[1].x, a[0].x);
  end
endmodule
