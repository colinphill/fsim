// fsim-expect-run: top=be_sv_sampled_class_property_time_zero_null std=2017
// fsim-expect-text: null or stale SystemVerilog class handle
// fsim-expect-run: top=sv_sva_sampled_null_handle std=2017
// fsim-expect-text: null or stale SystemVerilog class handle
// SPDX-License-Identifier: Apache-2.0
// Topic file: 2 run-time error designs, each its own case (run_runtime_error.cmake).

// ==== be_sv_sampled_class_property_time_zero_null ====
// IEEE 1800-2023 16.5.1 and 8.4: at time 0 a sampled value is the default
// sampled value, evaluated through the expression's variables. h is a static
// variable no declaration assigns, so its default sampled value is null, and
// $sampled(h.p) at time 0 reads a property through a null handle, which is
// an error, although the initial procedure has already created the object.
// (Vivado xsim 2025.2.1 also stops: "Accessing non-static members of a null
// object is not allowed".)
class C_c1;
  int p;
endclass
module be_sv_sampled_class_property_time_zero_null;
  C_c1 h;
  initial begin
    h = new;
    $display("%0d", $sampled(h.p));
  end
endmodule
`resetall

// ==== sv_sva_sampled_null_handle ====
// IEEE 1800-2023 16.5.1, 8.4: $sampled(h.p) reads the property through the
// object h holds in the Preponed region of its time slot. In the slot at 5,
// h is null there (the process allocates its object later in the slot), so
// the read goes through a null handle, a run-time error, although h holds an
// object when the read runs.
class C_c2;
  int p;
endclass

module sv_sva_sampled_null_handle;
  C_c2 h;
  initial begin
    #5;
    h = new;
    h.p = 1;
    $display("sampled %0d", $sampled(h.p));
  end
endmodule
`resetall
