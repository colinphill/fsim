// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 8.25.1, 6.18: a local type parameter of a class
// selects a typedef through its type parameter X bound to a specialization
// of a type-parameterized class (`localparam type T1 = X::T`), and types a
// property with it: the typedef is the bound specialization's, byte for
// C #(byte), shortint for C #(shortint) and the default bit for C.
module top;
  class C #(type U = bit);
    typedef U T;
  endclass

  class P #(type X = C);
    localparam type T1 = X::T;
    T1 x;
    function int bits();
      return $bits(x);
    endfunction
  endclass

  int failures;

  initial begin
    static P #(C #(byte)) pb = new;
    static P #(C #(shortint)) ps = new;
    static P pd = new;
    if ($bits(pb.x) != 8 || $bits(ps.x) != 16 || $bits(pd.x) != 1)
      failures++;
    if (pb.bits() != 8 || ps.bits() != 16 || pd.bits() != 1) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
