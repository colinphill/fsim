// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 13.4.1, 6.12.1, 6.12.2: a function's return value is
// assigned to its declared return type, so a shortreal value returned from
// a real function converts to real (and a real value returned from a
// shortreal function rounds to shortreal), whether it is a shortreal
// parameter, local parameter or variable. Expected values follow from the
// LRM (shortreal 0.25, 0.5, 0.75 and 0.1 rounded to IEEE 754 single);
// not verified on a commercial simulator.
module top;
  localparam shortreal P = 0.25;
  parameter shortreal Q = 0.5;
  shortreal v = 0.75;
  real r = 0.1;
  function real from_local(); return P; endfunction
  function real from_parameter(); return Q; endfunction
  function real from_variable(); return v; endfunction
  function shortreal narrowed(); return r; endfunction
  initial begin
    #0;
    if (from_local() == 0.25 && from_parameter() == 0.5
        && from_variable() == 0.75 && narrowed() == shortreal'(0.1))
      $display("PASS");
    else
      $display("FAIL %0.9f %0.9f %0.9f %0.9f", from_local(),
        from_parameter(), from_variable(), narrowed());
  end
endmodule
