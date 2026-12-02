// fsim: top=be_f_be18_inline_constraint_hier std=2017
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2017 18.7, 23.6: a name in an inline constraint that the
// randomized object does not declare resolves in the calling scope; a
// hierarchical reference to a module variable (`sub1.v`) is its value
// (found F-BE-18: randomize() returned 0 silently). A name through the
// randomized handle (`h.x`) is the random variable itself.
// Values checked on Vivado xsim 2025.2.1.
module be_f_be18_sub; int v = 7; endmodule
class be_f_be18_c;
  rand int x;
  rand int y;
  int lim = 3;
endclass
module be_f_be18_inline_constraint_hier;
  be_f_be18_sub sub1 ();
  be_f_be18_c h;
  be_f_be18_c arr [2];
  int ok1, ok2, ok3, ok4, ok5;
  int x1, x2, y2, x3, x4, y5;
  initial begin
    h = new;
    arr[0] = new; arr[1] = new;
    #1;
    ok1 = h.randomize() with { x == sub1.v; };
    x1 = h.x;
    ok2 = arr[1].randomize() with { x == sub1.v + 1; y > 0; y < 2; };
    x2 = arr[1].x; y2 = arr[1].y;
    ok3 = h.randomize() with { x == lim; };
    x3 = h.x;
    ok4 = h.randomize() with { h.x == 5; };
    x4 = h.x;
    ok5 = h.randomize() with { y == h.lim + 1; };
    y5 = h.y;
    if (ok1 && ok2 && ok3 && ok4 && ok5 && x1 == 7 && x2 == 8 && y2 == 1
        && x3 == 3 && x4 == 5 && y5 == 4)
      $display("PASS");
    else
      $display("FAIL: ok %0d %0d %0d %0d %0d x1=%0d x2=%0d y2=%0d x3=%0d x4=%0d y5=%0d",
        ok1, ok2, ok3, ok4, ok5, x1, x2, y2, x3, x4, y5);
    $finish;
  end
endmodule
