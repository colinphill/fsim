// SPDX-License-Identifier: Apache-2.0
// A typedef a class inherits through a base named by a type parameter
// (`class mixin #(type B) extends B;`, IEEE 1800-2023 8.13, 8.25): an
// unqualified use names B's typedef in each specialization, inside the class
// and through its class scope (`mixin#(base_b)::value_t`, 8.23). A typedef
// selected through a written specialization (`sized#(8)::t`) is that
// specialization's, `sized#()::t` the default's (8.25.1). Without a default
// for the type parameter, the name is still the base's member.
class base_b;
  typedef logic [10:0] value_t;
endclass
class base_c;
  typedef logic [3:0] value_t;
endclass
class sized #(int N = 4);
  typedef logic [N-1:0] t;
endclass
class mixin #(type B = base_b) extends B;
  value_t x;
  function int width(); return $bits(x); endfunction
endclass
class bare #(type B) extends B;
  value_t x;
  function int width(); return $bits(x); endfunction
endclass
module top;
  initial begin
    mixin #(base_b) m;
    mixin #(base_c) n;
    bare #(base_b) bb;
    bare #(base_c) bc;
    m = new;
    n = new;
    bb = new;
    bc = new;
    $display("sn m %0d %0d", m.width(), $bits(mixin#(base_b)::value_t));
    $display("sn n %0d %0d", n.width(), $bits(mixin#(base_c)::value_t));
    $display("sn s %0d %0d", $bits(sized#(8)::t), $bits(sized#()::t));
    $display("sn b %0d %0d", bb.width(), bc.width());
  end
endmodule
