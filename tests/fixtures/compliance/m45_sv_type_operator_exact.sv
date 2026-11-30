// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 6.23: `var type(e) v;` declares v with the type of e, in a
// module and in a procedural block (A.2.8): an associative array (7.8), an
// element of a fixed-size array (7.4.6) and a structure member (7.2), and a
// fixed-size array over an associative type (7.4.2). Values verified on
// Vivado xsim 2025.2.1.
module top;
  typedef struct { int a; bit [3:0] b; } s_t;
  s_t s;
  int aa[byte];
  int arr [3][5];
  bit [3:0] nib;
  var type(aa) copy;
  var type(arr[0]) row;
  var type(s.b) sb;
  var type(nib) n;
  var type(aa) pair [2];
  int failures;
  initial begin
    var type(aa) local_copy;
    var type(s.a) local_a;
    aa[-1] = 3;
    aa[8'sd5] = 4;
    copy = aa;
    local_copy = aa;
    pair[1] = aa;
    local_a = -7;
    n = 4'hf;
    if ($bits(n) != 4 || n != 4'hf) failures++;
    if ($size(row) != 5 || $bits(sb) != 4 || $bits(local_a) != 32) failures++;
    if (copy[-1] != 3 || local_copy[5] != 4 || copy.num() != 2) failures++;
    if (pair[1].num() != 2 || pair[0].num() != 0 || local_a != -7) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
