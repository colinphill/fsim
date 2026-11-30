// fsim-expect: FSIM-ELAB-SVSELECT-002 top=top
// fsim-expect-text: method 'get' cannot be called: class
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 8.13: `C #(T)` extends its type parameter, so the
// method `get` its body and its handles call is the one the class each
// specialization binds T to declares. `C #(E)` binds E, which declares no
// `get`: elaboration reports the call. Vivado xsim 2025.2.1 rejects it at
// xelab too (VRFC 10-2991).
class B;
  function int get(); return 1; endfunction
endclass
class E;
  int v;
endclass
class C #(type T = B) extends T;
endclass
module top;
  C #(E) c;
  int x;
  initial begin
    c = new;
    x = c.get();
  end
endmodule
