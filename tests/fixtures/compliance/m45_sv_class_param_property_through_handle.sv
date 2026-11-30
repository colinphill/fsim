// fsim: top=top std=2023
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 7.4, 7.10, 8.4: an unpacked array property declared
// with a class parameter has, in each specialization, the type that
// specialization's parameters give it: `T items[N]` of `box #(byte, 2)`
// holds two bytes. Reached through a handle of each specialization (and
// through a derived class's handle), it is read and written element by
// element, as a whole by an assignment pattern, and through its array
// methods; specializations of one class coexist, each with its own type.
// Values verified on Vivado xsim 2025.2.1.
class box #(type T = int, int N = 3);
  T items[N];
  T q[$];
  T d[];
  T a[int];
endclass
class sized #(int N = 3);
  int items[N];
endclass
class kind #(type T = int);
  T items[3];
endclass
class derived extends box #(shortint, 4);
  function int last();
    return items[3];
  endfunction
endclass
module top;
  int failures;
  initial begin
    static box #(byte, 2) narrow = new;
    static box #(int) wide = new;
    static box narrow_default = new;
    static sized #(5) five = new;
    static sized three = new;
    static kind #(byte) bytes = new;
    static kind #(logic [11:0]) twelve = new;
    static derived sub = new;
    // Element writes keep the element type (byte wraps, signed).
    narrow.items[1] = 8'd200;
    wide.items[2] = 30;
    narrow_default.items[2] = 31;
    if (narrow.items[1] != -56) failures++;
    if (wide.items[2] != 30) failures++;
    if (narrow_default.items[2] != 31) failures++;
    if ($size(narrow.items) != 2 || $size(wide.items) != 3) failures++;
    if ($bits(narrow.items[0]) != 8 || $bits(wide.items[0]) != 32) failures++;
    // A whole-array assignment pattern takes the specialization's size.
    narrow.items = '{8'sd5, -8'sd1};
    if (narrow.items[0] != 5 || narrow.items[1] != -1) failures++;
    // A value parameter sizes the array.
    five.items[4] = 44;
    three.items[2] = 22;
    if (five.items[4] != 44 || $size(five.items) != 5) failures++;
    if (three.items[2] != 22 || $size(three.items) != 3) failures++;
    // A type parameter alone.
    bytes.items[0] = 8'hff;
    twelve.items[1] = 12'habc;
    if (bytes.items[0] != -1 || $bits(bytes.items[0]) != 8) failures++;
    if (twelve.items[1] != 12'habc || $bits(twelve.items[1]) != 12) failures++;
    // Queue, dynamic and associative arrays of a type parameter.
    narrow.q.push_back(8'd129);
    narrow.q.push_back(8'd2);
    narrow.d = new[3];
    narrow.d[2] = 8'd130;
    narrow.a[7] = 8'd131;
    if (narrow.q.size() != 2 || narrow.q[0] != -127 || narrow.q[1] != 2)
      failures++;
    if (narrow.d.size() != 3 || narrow.d[2] != -126) failures++;
    if (narrow.a[7] != -125 || !narrow.a.exists(7)) failures++;
    if (narrow.q.sum() != -125) failures++;
    // An inherited property has the base specialization's type.
    sub.items[3] = 16'h8001;
    if (sub.last() != -32767 || $size(sub.items) != 4) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
