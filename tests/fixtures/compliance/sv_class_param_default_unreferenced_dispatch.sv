// fsim: top=sv_class_param_default_unreferenced_dispatch
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 8.25.1, 8.20: a parameterized class is a type only
// through a specialization the design names; imp_b is named only as
// imp_b#(int, sv_cpdu_sb) and imp_b#(int, sv_cpdu_sb2), never bare, so its
// default specialization (IMP = int, where `m_imp.write_b(t)` names no
// method) does not exist. A virtual write called through the base class
// handle runs each object's own specialization: total=3 and 40. Expected
// values from the LRM and Vivado xsim 2025.2.1.
class sv_cpdu_sb;
  int total;
  function void write_b(int t);
    total += t;
  endfunction
endclass

class sv_cpdu_sb2;
  int total;
  function void write_b(int t);
    total += 10 * t;
  endfunction
endclass

virtual class sv_cpdu_base_if #(type T = int);
  pure virtual function void write(T t);
endclass

class sv_cpdu_imp_b #(type T = int, type IMP = int) extends sv_cpdu_base_if #(T);
  IMP m_imp;
  function new(IMP imp);
    m_imp = imp;
  endfunction
  virtual function void write(input T t);
    m_imp.write_b(t);
  endfunction
endclass

module sv_class_param_default_unreferenced_dispatch;
  initial begin
    static sv_cpdu_sb s = new;
    static sv_cpdu_sb2 s2 = new;
    static sv_cpdu_imp_b #(int, sv_cpdu_sb) i = new(s);
    static sv_cpdu_imp_b #(int, sv_cpdu_sb2) i2 = new(s2);
    sv_cpdu_base_if #(int) b;
    b = i;
    b.write(3);
    b = i2;
    b.write(4);
    if (s.total == 3 && s2.total == 40)
      $display("PASS");
    else
      $display("FAIL total=%0d %0d", s.total, s2.total);
  end
endmodule
