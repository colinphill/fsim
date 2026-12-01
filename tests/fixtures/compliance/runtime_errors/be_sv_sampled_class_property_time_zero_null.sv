// fsim-expect-run: top=be_sv_sampled_class_property_time_zero_null std=2017
// fsim-expect-text: null or stale SystemVerilog class handle
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 16.5.1 and 8.4: at time 0 a sampled value is the default
// sampled value, evaluated through the expression's variables. h is a static
// variable no declaration assigns, so its default sampled value is null, and
// $sampled(h.p) at time 0 reads a property through a null handle, which is
// an error, although the initial procedure has already created the object.
// (Vivado xsim 2025.2.1 also stops: "Accessing non-static members of a null
// object is not allowed".)
class C;
  int p;
endclass
module be_sv_sampled_class_property_time_zero_null;
  C h;
  initial begin
    h = new;
    $display("%0d", $sampled(h.p));
  end
endmodule
