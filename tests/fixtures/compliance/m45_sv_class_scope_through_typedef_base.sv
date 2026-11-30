// fsim: top=m45_sv_class_scope_through_typedef_base
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 6.18, 8.13, 8.23 and 8.25.1: a typedef selected through a
// class scope names the type the selected specialization declares. Through
// a typedef of a specialization (`typedef C #(8) c8_t; c8_t::t`) it is the
// typedef of C #(8); through a class that inherits it (`D::t`, D extends
// B #(8)) it is the typedef of the base specialization the extends clause
// selects, also when that clause names the derived class's own parameter
// (`E #(6)::t`, E #(N) extends B #(N)), and through an imported package
// typedef whose actual is a package parameter, also named with its
// package (`pkg::cp_t::t`). Static methods selected the same
// ways run in those specializations. Expected values from the LRM and
// Vivado xsim 2025.2.1.
class B #(int W = 4);
  typedef logic [W-1:0] t;
  static function t ones();
    return '1;
  endfunction
endclass

class D extends B #(8);
endclass

class E #(int N = 1) extends B #(N);
endclass

class C #(int W = 2);
  typedef logic [W-1:0] t;
  static function int width();
    return W;
  endfunction
endclass

typedef C #(8) c8_t;

// A package typedef of a specialization whose actual is a package
// parameter, imported: the actual means the package's parameter (26.3).
package m45_cstb_pkg;
  parameter int PW = 5;
  class PC #(int W = 2);
    typedef logic [W-1:0] t;
    static function int width();
      return W;
    endfunction
  endclass
  typedef PC #(PW) cp_t;
endpackage
import m45_cstb_pkg::*;

module m45_sv_class_scope_through_typedef_base;
  D::t x;
  c8_t::t y;
  E #(6)::t z;
  cp_t::t p;
  m45_cstb_pkg::cp_t::t q;
  initial begin
    x = D::ones();
    z = E #(6)::ones();
    if ($bits(x) == 8 && $bits(y) == 8 && $bits(z) == 6 && x == 8'hff
        && z == 6'h3f && c8_t::width() == 8 && $bits(p) == 5
        && $bits(q) == 5 && cp_t::width() == 5)
      $display("PASS");
    else
      $display("FAIL bits=%0d/%0d/%0d/%0d/%0d x=%h z=%h w=%0d/%0d", $bits(x),
               $bits(y), $bits(z), $bits(p), $bits(q), x, z, c8_t::width(),
               cp_t::width());
  end
endmodule
