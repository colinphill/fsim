// fsim: top=sv_class_name_type_actual_20261125
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 23.10: a class name is a data type, so it can be the
// actual of a type parameter of a class (Box #(C)) or of a module
// (holder #(C)). The parameter then is that class type: `new` constructs
// it and its methods are those of the class named, distinct for C and D.
// Values checked on Vivado xsim 2025.2.1.
class C;
  int v = 7;
  function int get();
    return v;
  endfunction
endclass

class D extends C;
  function new();
    v = 11;
  endfunction
endclass

class Box #(type T = int);
  T item;
  function int peek();
    return item.get();
  endfunction
endclass

module sv_class_name_type_actual_holder #(type T = int) (output int got);
  T obj;
  initial begin
    obj = new;
    got = obj.get();
  end
endmodule

module sv_class_name_type_actual_20261125;
  Box #(C) bc;
  Box #(D) bd;
  int hc;
  int hd;
  sv_class_name_type_actual_holder #(C) holder_c (hc);
  sv_class_name_type_actual_holder #(.T(D)) holder_d (hd);
  initial begin
    bc = new;
    bc.item = new;
    bd = new;
    bd.item = new;
    #1;
    if (bc.peek() == 7 && bd.peek() == 11 && hc == 7 && hd == 11)
      $display("PASS");
    else
      $display("FAIL bc=%0d bd=%0d hc=%0d hd=%0d", bc.peek(), bd.peek(),
        hc, hd);
  end
endmodule
