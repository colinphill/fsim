// fsim: top=m45_sv_upward_subroutine_call
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 23.8, 13.4.1, 13.3, 7.2: a subroutine name declared in no
// scope of the calling module names the subroutine of the nearest enclosing
// instance whose module declares it, and the call runs on that instance:
// `base()` reads the parent's `offset` (each parent instance its own), a
// member is selected from an upward function's structure result
// (`pair().hi`), an upward task sets the parent's variable, and a function
// two levels up (`top_scale()`) is found past a parent that does not
// declare it. Values from the LRM. Vivado xsim 2025.2.1 agrees on the task
// and on `top_scale`, but its upward function calls read the parent's
// variables as 0 (b1=1 h1=100, b2=1 h2=100), though the parent's own call of
// `base()` reads them (22): the LRM runs the subroutine in the instance the
// search finds (23.8).
typedef struct { int lo; int hi; } usc_pair_t;
module usc_leaf (output int r_base, output int r_hi, output int r_top);
  initial begin
    #1;
    r_base = base() + 1;
    r_hi = pair().hi;
    r_top = top_scale(3);
    bump();
  end
endmodule
module usc_mid #(parameter int OFFSET = 0) (output int r_base, output int r_hi,
    output int r_top, output int bumps);
  int offset = OFFSET;
  function int base(); return offset * 10; endfunction
  function usc_pair_t pair(); pair.lo = offset; pair.hi = offset + 100; endfunction
  task bump(); bumps++; endtask
  usc_leaf leaf (r_base, r_hi, r_top);
endmodule
module m45_sv_upward_subroutine_call;
  function int top_scale(int v); return v * 7; endfunction
  int b1, h1, t1, n1, b2, h2, t2, n2;
  usc_mid #(.OFFSET(2)) m1 (b1, h1, t1, n1);
  usc_mid #(.OFFSET(5)) m2 (b2, h2, t2, n2);
  initial begin
    #2;
    if (b1 == 21 && h1 == 102 && t1 == 21 && n1 == 1
        && b2 == 51 && h2 == 105 && t2 == 21 && n2 == 1)
      $display("PASS");
    else
      $display("FAIL b1=%0d h1=%0d t1=%0d n1=%0d b2=%0d h2=%0d t2=%0d n2=%0d",
        b1, h1, t1, n1, b2, h2, t2, n2);
  end
endmodule
