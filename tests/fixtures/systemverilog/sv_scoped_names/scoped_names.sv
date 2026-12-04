// SPDX-License-Identifier: Apache-2.0
// Names written with `::` (IEEE 1800-2023 8.23, 26.3) and escaped
// identifiers that contain `::` (5.6.1), which are one identifier each,
// never a scope: package, class, typedef, member and nested-class names, a
// parameterized class's typedef (8.25), $unit (3.12.1), std (26.7) and a
// type parameter's typedef (8.25.1).
typedef logic [9:0] ut;
package \p::q ;
  typedef logic [6:0] t;
  int v = 11;
  function int f(); return 12; endfunction
endpackage
package p;
  typedef logic [2:0] t;
  int v = 21;
  class q;
    typedef logic [4:0] t;
    static int v = 22;
  endclass
endpackage
class \c::d ;
  typedef byte t;
  static int v = 31;
  class e;
    typedef logic [12:0] t;
    static int v = 33;
  endclass
endclass
class c;
  class d;
    typedef shortint t;
    static int v = 41;
  endclass
endclass
class C #(int N = 2);
  typedef logic [N-1:0] t;
  static int v = N * 10;
endclass
class W #(type T = C#(3));
  typedef T::t tt;
endclass
module top;
  \p::q ::t a;
  p::q::t b;
  \c::d ::t cc;
  c::d::t dd;
  \c::d ::e::t ee;
  C#(8)::t ct;
  $unit::ut u;
  W#(C#(5))::tt wt;
  initial begin
    std::process self;
    self = std::process::self();
    $display("sn w %0d %0d %0d %0d %0d", $bits(a), $bits(b), $bits(cc), $bits(dd), $bits(ee));
    $display("sn v %0d %0d %0d %0d %0d %0d", \p::q ::v, p::v, p::q::v, \c::d ::v, c::d::v, \c::d ::e::v);
    $display("sn f %0d", \p::q ::f());
    $display("sn k %0d %0d %0d %0d", $bits(ct), C#(8)::v, $bits(u), $bits(wt));
    $display("sn s %0d", self != null);
  end
endmodule
