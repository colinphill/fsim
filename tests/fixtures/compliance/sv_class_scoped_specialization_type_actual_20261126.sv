// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 8.25.1, 8.13: a class type parameter whose default is
// a specialization of a parameterized class (`type V = W#(byte)`), in a
// package and in the compilation unit. The default specialization and an
// explicit one each have their own V: its methods, its typedef V::t, and a
// base class named by the parameter (`extends P`). The explicit actual
// `p::W#(shortint)` is a class type named through its package with its own
// actuals (A.2.2.1 class_type), a data type actual (A.2.4). Values from the
// LRM and Vivado xsim 2025.2.1.
package p;
  class W #(type T = int);
    T x;
    function int width();
      return $bits(x);
    endfunction
  endclass
  class C #(type V = W#(byte));
    V v;
    function new();
      v = new;
    endfunction
    function int get();
      return v.width();
    endfunction
  endclass
endpackage

class UW #(type T = int);
  T x;
  typedef T t;
  function int width();
    return $bits(x);
  endfunction
endclass

class UB #(type T = int);
  T y;
  function int bw();
    return $bits(y);
  endfunction
endclass

class UC #(type V = UW#(byte));
  V v;
  V::t z;
  function new();
    v = new;
  endfunction
  function int get();
    return v.width() * 100 + $bits(z);
  endfunction
endclass

class UD #(type P = UB#(shortint)) extends P;
endclass

module top;
  initial begin
    static int failures = 0;
    static p::C pc = new;
    static p::C #(p::W#(shortint)) pd = new;
    static UC uc = new;
    static UC #(UW#(shortint)) ud = new;
    static UD ue = new;
    static UD #(UB#(longint)) uf = new;
    if (pc.get() != 8 || pd.get() != 16) begin
      $display("FAIL package %0d %0d", pc.get(), pd.get());
      failures++;
    end
    if (uc.get() != 808 || ud.get() != 1616) begin
      $display("FAIL unit %0d %0d", uc.get(), ud.get());
      failures++;
    end
    if (ue.bw() != 16 || uf.bw() != 64) begin
      $display("FAIL base %0d %0d", ue.bw(), uf.bw());
      failures++;
    end
    if (failures == 0) $display("PASS");
  end
endmodule
