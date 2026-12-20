// SPDX-License-Identifier: Apache-2.0
// fsim: top=sv_package_handle_initializers std=2017
// A package class handle is initialized by any expression, in declaration
// order, before the first process runs (IEEE 1800-2017 6.21, 8.7).
package sv_package_handle_initializers_pkg;
  class root;
    static local root one;
    int value = 7;
    static function root get();
      if (one == null) one = new;
      return one;
    endfunction
  endclass

  class pool #(type T = int);
    static local pool#(T) one;
    static function pool#(T) get();
      if (one == null) one = new;
      return one;
    endfunction
  endclass

  typedef pool#(int) int_pool;

  function automatic root find();
    return root::get();
  endfunction

  const root top = root::get();
  root without_arguments = root::get;
  const pool#(byte) bytes = pool#(byte)::get();
  int_pool ints = int_pool::get();
  root called = find();
  root copied = called;
  root chosen = (copied == null) ? null : copied;
  root fresh = new;
  int number = top.value + 1;
endpackage

module sv_package_handle_initializers;
  import sv_package_handle_initializers_pkg::*;
  initial begin
    if (top != null && top == root::get() && without_arguments == top
        && bytes == pool#(byte)::get() && ints == pool#(int)::get()
        && called == top && copied == top && chosen == top
        && fresh != null && fresh != top && number == 8)
      $display("PASS");
    else
      $display("FAIL %0d %0d %0d %0d %0d %0d", top == null, bytes == null, ints == null,
        called == null, chosen == null, number);
  end
endmodule
