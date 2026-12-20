// SPDX-License-Identifier: Apache-2.0
// fsim: top=sv_inherited_class_typedefs std=2017
// A class inherits the typedefs of its base classes, with the specialization
// each extends clause names; they hide the items of the same name outside the
// class (IEEE 1800-2017 8.13, 8.25, 23.9). `C::t` names the class C visible
// there, whatever classes of that name other modules declare (8.23).
package sv_inherited_class_typedefs_pkg;
  class item;
    int value;
    function new(int v = 0);
      value = v;
    endfunction
  endclass
  class base;
    typedef enum {NEVER, STARTED, FINISHED} state;
    typedef int number;
  endclass
  class holder #(type T = int, int W = 4) extends base;
    typedef T item_t;
    typedef logic [W-1:0] vector;
  endclass
  class middle extends holder#(item, 6);
  endclass
endpackage

module sv_inherited_class_typedefs_first(output int total);
  class node;
    typedef byte word;
    typedef enum {A, B} letter;
  endclass
  node::word value;
  node::letter letter;
  initial begin
    letter = node::B;
    total = $bits(value) + int'(letter);
  end
endmodule

module sv_inherited_class_typedefs_second(output int total);
  class node;
    typedef shortint word;
    typedef enum {X, Y, A, B} letter;
  endclass
  node::word value;
  node::letter letter;
  initial begin
    letter = node::B;
    total = $bits(value) + int'(letter);
  end
endmodule

module sv_inherited_class_typedefs;
  import sv_inherited_class_typedefs_pkg::*;
  typedef byte number;
  typedef byte vector;

  class leaf extends middle;
    state states[int];
    number numbers[$];
    item_t first;
    vector bits;

    function state run(number n);
      vector all;
      item_t made = new(n);
      states[n] = FINISHED;
      numbers.push_back(n);
      first = made;
      all = '1;
      bits = all;
      return states[n];
    endfunction
  endclass

  class generic_leaf #(type T = item) extends holder#(T, 9);
    typedef shortint number;
    item_t made;
    vector bits;
    number own;
    state current;

    function void run();
      made = new(8);
      bits = '1;
      own = '1;
      current = STARTED;
    endfunction
  endclass

  int first_total, second_total;
  sv_inherited_class_typedefs_first first(first_total);
  sv_inherited_class_typedefs_second second(second_total);

  initial begin
    automatic leaf l = new;
    automatic generic_leaf#(item) g = new;
    automatic base::state result = l.run(300);
    automatic bit ok = 1;
    g.run();
    if (result != base::FINISHED || l.numbers[0] != 300 || l.first.value != 300) begin
      $display("FAIL leaf: %0d %0d %0d", result, l.numbers[0], l.first.value);
      ok = 0;
    end
    if ($bits(l.bits) != 6 || l.bits !== 6'h3f || $bits(g.bits) != 9 || g.bits !== 9'h1ff) begin
      $display("FAIL vectors: %0d %b %0d %b", $bits(l.bits), l.bits, $bits(g.bits), g.bits);
      ok = 0;
    end
    if (g.made.value != 8 || $bits(g.own) != 16 || g.current != base::STARTED) begin
      $display("FAIL generic leaf: %0d %0d %0d", g.made.value, $bits(g.own), g.current);
      ok = 0;
    end
    #1;
    if (first_total != 9 || second_total != 19) begin
      $display("FAIL classes of one name: %0d %0d", first_total, second_total);
      ok = 0;
    end
    if (ok)
      $display("PASS");
  end
endmodule
