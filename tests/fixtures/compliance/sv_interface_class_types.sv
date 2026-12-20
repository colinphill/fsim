// fsim: top=sv_interface_class_types std=2017
// SPDX-License-Identifier: Apache-2.0
// An interface class inherits the typedefs of every interface class it
// extends (IEEE 1800-2017 8.26.3), in its own method types and through its
// class scope (8.23); one reached over two paths is one type (8.26.6.3).
interface class counts_i;
  typedef int count_t;
  pure virtual function count_t total();
endclass

interface class sizes_i;
  typedef byte small_t;
  pure virtual function small_t narrow(small_t value);
endclass

interface class left_i extends counts_i;
endclass

interface class right_i extends counts_i, sizes_i;
endclass

interface class both_i extends left_i, right_i;
  pure virtual function count_t doubled(count_t value);
  pure virtual function small_t lowest();
endclass

class worker implements both_i;
  virtual function int total();
    return 300;
  endfunction
  virtual function byte narrow(byte value);
    return value + 1;
  endfunction
  virtual function int doubled(int value);
    return 2 * value;
  endfunction
  virtual function byte lowest();
    return -5;
  endfunction
endclass

module sv_interface_class_types;
  both_i::count_t wide = 300;
  both_i::small_t tiny = both_i::small_t'(300);
  initial begin
    worker object;
    both_i both;
    right_i right;
    object = new;
    both = object;
    right = both;
    if (both.total() != 300 || both.doubled(200) != 400 || both.lowest() != -5
        || both.narrow(8'd127) != -128 || right.narrow(1) != 2 || right.total() != 300)
      $display("FAIL calls: %0d %0d %0d", both.total(), both.doubled(200), both.lowest());
    else if (wide != 300 || tiny != 44 || $bits(tiny) != 8)
      $display("FAIL types: %0d %0d %0d", wide, tiny, $bits(tiny));
    else
      $display("PASS");
  end
endmodule
