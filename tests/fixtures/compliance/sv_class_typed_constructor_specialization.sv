// fsim: top=sv_class_typed_constructor_specialization
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.8, 8.25, 6.22: classes declared inside a module. A typed
// constructor call `C#(.t(23))::new` constructs an object of the
// specialization it names, C#(23), whatever the handle it is assigned to;
// the class's default specialization (t = 12) is never named. The
// constructor sees t = 23 (a = 41 - 23 = 18) and the object casts to a
// C#(23) handle of the same instance. A plain `new` through a C#(23) handle
// builds the same specialization, so its object casts back from a base
// handle as well (a = 40 - 23 = 17), and not to a C#(24) handle. Expected
// values from the LRM and Vivado xsim 2025.2.1.
module sv_class_typed_constructor_specialization;
  class sv_ctcs_base;
    int s = 2;
    function new(int def = 3);
      s = def;
    endfunction
  endclass

  class sv_ctcs_param #(int t = 12) extends sv_ctcs_base;
    int a;
    function new(int def = 42);
      super.new(def + 3);
      a = def - t;
    endfunction
  endclass

  sv_ctcs_base base_obj, plain_base;
  sv_ctcs_param #(23) typed, plain, plain_cast;
  sv_ctcs_param #(24) other;
  initial begin
    base_obj = sv_ctcs_param#(.t(23))::new(.def(41));
    plain = new(40);
    plain_base = plain;
    if ($cast(typed, base_obj) && base_obj.s == 44 && typed.a == 18
        && $cast(plain_cast, plain_base) && plain_cast.a == 17
        && plain_base.s == 43 && !$cast(other, plain_base) && other == null)
      $display("PASS");
    else
      $display("FAIL s=%0d", base_obj.s);
  end
endmodule
