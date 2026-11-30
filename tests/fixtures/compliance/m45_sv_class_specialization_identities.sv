// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 6.22.1: each specialization of a parameterized class
// has its own static properties; actuals that match name the same
// specialization (logic [3:0] and reg [3:0] are one type, bit [3:0] is
// another), #() names the default specialization (8.25.1), and a string
// default gives the same specialization as the equal explicit actual.
// 8.25, 6.18: a type actual specializes typedefs and variables declared in
// a method and in a block nested in it. 8.6, 8.10, 13.4.2: class methods,
// static ones included, have automatic lifetime, so an initialized local
// is initialized on every call. These replace the frontend class
// specializer's unit tests (owner Q-m45-25). Values verified on Vivado xsim
// 2025.2.1.
class Box #(type T = logic [3:0]);
  static int count;
endclass
class Named #(string FIELD = "config");
  static int count;
endclass
class Holder #(type T = int);
  function int local_widths();
    typedef T item_t;
    item_t x;
    begin
      item_t y;
      return $bits(x) * 100 + $bits(y);
    end
  endfunction
  function int bump();
    int calls = 0;
    calls++;
    return calls;
  endfunction
  static function int static_bump();
    int calls = 0;
    calls++;
    return calls;
  endfunction
  function int factorial(int n);
    int rest;
    if (n <= 1) return 1;
    rest = factorial(n - 1);
    return n * rest;
  endfunction
endclass
module top;
  int failures;
  Holder #(bit [4:0]) h5 = new;
  Holder hd = new;
  initial begin
    Box #(logic [3:0])::count = 5;
    if (Box #(reg [3:0])::count != 5) failures++;
    if (Box #()::count != 5) failures++;
    if (Box #(bit [3:0])::count != 0) failures++;
    Named #()::count = 3;
    if (Named #("config")::count != 3) failures++;
    if (Named #("other")::count != 0) failures++;
    if (h5.local_widths() != 505) failures++;
    if (hd.local_widths() != 3232) failures++;
    void'(h5.bump());
    if (h5.bump() != 1) failures++;
    void'(Holder #(bit [4:0])::static_bump());
    if (Holder #(bit [4:0])::static_bump() != 1) failures++;
    if (h5.factorial(5) != 120) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
