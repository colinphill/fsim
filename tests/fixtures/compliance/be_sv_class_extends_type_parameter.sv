// fsim: top=be_sv_class_extends_type_parameter
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.13, 8.25: a parameterized class may extend its own type
// parameter (a mixin); a property or method the base declares (x, twice)
// is found through that base when the class is specialized. A system task
// or function called there (`$bits`, `$sformatf`) is that system task or
// function, never a member the base might declare: a system_tf_identifier
// names no class member (5.6.3, 20.1). In mixin#(base_a), sum() == 3 + 4
// and sizes() == $bits(y) * 100 + the length of "3" (32 * 100 + 1); in
// mixin#(base_b), x is 10, so sum() == 14 and sizes() == 3202.
// (Vivado xsim 2025.2.1 prints PASS.)
class base_a;
  int x = 3;
  function int twice();
    return 2 * x;
  endfunction
endclass

class base_b;
  int x = 10;
  function int twice();
    return 2 * x;
  endfunction
endclass

class mixin #(type B = base_a) extends B;
  int y;
  function int sum();
    y = 4;
    return x + y;
  endfunction
  function int sizes();
    string s;
    s = $sformatf("%0d", x);
    return $bits(y) * 100 + s.len();
  endfunction
  function int doubled();
    return twice() + $bits(byte);
  endfunction
endclass

module be_sv_class_extends_type_parameter;
  mixin #(base_a) a;
  mixin #(base_b) b;
  initial begin
    a = new;
    b = new;
    if (a.sum() == 7 && a.sizes() == 3201 && a.doubled() == 14
        && b.sum() == 14 && b.sizes() == 3202 && b.doubled() == 28)
      $display("PASS");
    else
      $display("FAIL %0d %0d %0d %0d %0d %0d", a.sum(), a.sizes(),
               a.doubled(), b.sum(), b.sizes(), b.doubled());
  end
endmodule
