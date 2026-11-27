// SPDX-License-Identifier: Apache-2.0
// DPI import formal and result types named through a package or a class
// (IEEE 1800-2023 35.5.4, 35.5.6, 26.3, 8.23): the formal types are the
// declared data types, so p1::t and p2::t are the two packages' own
// typedefs although they share a name, and holder::t is the class's
// typedef. p3::holder::t is the typedef of the package's class of the
// same name, and s_t comes through a $unit wildcard import. Each
// structure passes by pointer in the C compiler's layout (H.7.8); the int
// unsigned typedef p2::w_t is an output by pointer and the result type
// p2::r_t a small value (35.5.5). Values from the LRM and Vivado xsim
// 2025.2.1 (same-named typedefs renamed there, XSIM 43-3409).
package p1;
  typedef struct {
    int a;
    int b;
  } t;
endpackage

package p2;
  typedef struct {
    byte c;
  } t;
  typedef int unsigned w_t;
  typedef shortint r_t;
endpackage

class holder;
  typedef struct {
    shortint s;
    int i;
  } t;
endclass

// A class of the same name in a package declares its own typedef t
// (8.23); a $unit import names it through the package and the class.
package p3;
  class holder;
    typedef struct {
      byte b;
      int n;
    } t;
  endclass
endpackage

package p4;
  typedef struct {
    int k;
    shortint m;
  } s_t;
endpackage

// $unit imports see the packages imported before them (26.3): s_t is
// p4::s_t through the wildcard import.
import p4::*;
import "DPI-C" function int dpi_pt_wild(input s_t x);
import "DPI-C" function int dpi_pt_nested(input p3::holder::t x);

module top;
  import "DPI-C" function int dpi_pt_first(input p1::t x);
  import "DPI-C" function p2::r_t dpi_pt_second(input p2::t x,
      output p2::w_t y);
  import "DPI-C" function int dpi_pt_class(input holder::t x);

  p1::t v1;
  p2::t v2;
  p2::w_t w;
  holder::t v3;
  s_t v4;
  p3::holder::t v5;
  initial begin
    v1.a = 3;
    v1.b = 4;
    v2.c = 9;
    v3.s = -2;
    v3.i = 100;
    v4.k = 7;
    v4.m = -3;
    v5.b = 5;
    v5.n = 60;
    $display("#c first=%0d", dpi_pt_first(v1));
    $display("#c second=%0d w=%0d", dpi_pt_second(v2, w), w);
    $display("#c class=%0d", dpi_pt_class(v3));
    $display("#c wild=%0d", dpi_pt_wild(v4));
    $display("#c nested=%0d", dpi_pt_nested(v5));
  end
endmodule
