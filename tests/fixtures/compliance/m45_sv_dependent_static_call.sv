// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.23, 8.25.1, 8.13: `T::f()` with T a type parameter calls
// the static member f of the class T's actual binds: an inherited member
// (m1 from base_m), another class (m2), and a parameterized class
// specialization whose member reads its own parameter (gen #(5): N = 5).
// Values verified on Vivado xsim 2025.2.1.
class base_m;
  static function int make(); return 42; endfunction
endclass
class m1 extends base_m;
  static function string type_name(); return "m1"; endfunction
endclass
class m2;
  static function int make(); return 7; endfunction
  static function string type_name(); return "m2"; endfunction
endclass
class gen #(int N = 1);
  static function int make(); return N * 10; endfunction
  static function string type_name(); return "gen"; endfunction
endclass
class user #(type T = m1);
  static function int run(); return T::make(); endfunction
  static function string nm(); return {"<", T::type_name(), ">"}; endfunction
endclass
module top;
  int failures;
  initial begin
    if (user#(m1)::run() != 42 || user#(m1)::nm() != "<m1>") failures++;
    if (user#(m2)::run() != 7 || user#(m2)::nm() != "<m2>") failures++;
    if (user#(gen#(5))::run() != 50 || user#(gen#(5))::nm() != "<gen>")
      failures++;
    if (user#()::run() != 42) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
