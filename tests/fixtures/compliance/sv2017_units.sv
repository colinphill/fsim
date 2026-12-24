// fsim: top=be_f_be18_inline_constraint_hier top=bf_sv_wide_associative top=sv_associative_invalid_index top=sv_bits_type_parameter_bounds top=b58_block_wildcard_import_scope top=sv_builtin_method_signed top=sv_child_instance_rules top=sv_class_construction_in_methods top=sv_class_handle_fixed_array_range_index_20261015 top=sv_class_handle_fixed_array_wide_index_invalid_20261015 top=b57_class_handle_multidim_index_batch57 top=sv_class_method_default_arguments_batch58_20261014 top=sv_class_statements top=sv_compilation_unit top=sv_constraint_shadowed_members top=sv_declarations_and_calls top=sv_enum_method_receivers top=sv_enum_methods top=sv_for_assigns_loop_variable top=sv_local_queue_output_index std=2017
// SPDX-License-Identifier: Apache-2.0
// Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== be_f_be18_inline_constraint_hier ====
// IEEE 1800-2017 18.7, 23.6: a name in an inline constraint that the
// randomized object does not declare resolves in the calling scope; a
// hierarchical reference to a module variable (`sub1.v`) is its value
// (found F-BE-18: randomize() returned 0 silently). A name through the
// randomized handle (`h.x`) is the random variable itself.
// Values checked on Vivado xsim 2025.2.1.
module be_f_be18_sub; int v = 7; endmodule
class be_f_be18_c;
  rand int x;
  rand int y;
  int lim = 3;
endclass
module be_f_be18_inline_constraint_hier;
  be_f_be18_sub sub1 ();
  be_f_be18_c h;
  be_f_be18_c arr [2];
  int ok1, ok2, ok3, ok4, ok5;
  int x1, x2, y2, x3, x4, y5;
  initial begin
    h = new;
    arr[0] = new; arr[1] = new;
    #1;
    ok1 = h.randomize() with { x == sub1.v; };
    x1 = h.x;
    ok2 = arr[1].randomize() with { x == sub1.v + 1; y > 0; y < 2; };
    x2 = arr[1].x; y2 = arr[1].y;
    ok3 = h.randomize() with { x == lim; };
    x3 = h.x;
    ok4 = h.randomize() with { h.x == 5; };
    x4 = h.x;
    ok5 = h.randomize() with { y == h.lim + 1; };
    y5 = h.y;
    if (ok1 && ok2 && ok3 && ok4 && ok5 && x1 == 7 && x2 == 8 && y2 == 1
        && x3 == 3 && x4 == 5 && y5 == 4)
      $display("PASS");
    else
      $display("FAIL: ok %0d %0d %0d %0d %0d x1=%0d x2=%0d y2=%0d x3=%0d x4=%0d y5=%0d",
        ok1, ok2, ok3, ok4, ok5, x1, x2, y2, x3, x4, y5);
    $finish;
  end
endmodule


// ==== bf_sv_wide_associative ====
// IEEE 1800-2023 7.8, 7.9, 7.12.3: associative arrays of elements wider
// than 64 bits, indexed by int: reads, writes, a missing entry's value
// (the element type's default, then `default:`), exists, delete, traversal
// (first, next, last, prev), whole-array copy, and, in a second process,
// an array method (sum) on another such array. fsim holds them in the
// kernel's wide layout; the array whose method the layout does not run stays
// in the reference format, and the first process still compiles.
// Checked on Vivado xsim 2025.2.1: PASS (nvc has no SystemVerilog).
module bf_sv_wide_associative;
  logic [99:0] book [int];
  logic [99:0] summed [int];
  logic [99:0] other [int];
  bit method_done = 0;
  int failures = 0;

`define CHECK(ok, what) if (!(ok)) begin $display("FAIL %s", what); failures++; end

  task automatic local_copy(output int n, output logic [99:0] last);
    logic [99:0] mine [int];
    mine = book;
    mine[1000] = {100{1'b1}};
    n = mine.num();
    void'(mine.last(n));
    last = mine[n];
  endtask

  initial begin
    logic [99:0] v;
    int key;
    int n;
    for (int i = 0; i < 20; i++) begin
      v = 100'(i) * 100'd1_000_003;
      v[99] = i[0];
      book[i * 7 - 30] = v;
    end
    `CHECK(book.num() == 20, "num")
    `CHECK(book.exists(-30) && book.exists(103) && !book.exists(0), "exists")
    v = book[-23];
    `CHECK(v[63:0] == 64'd1_000_003 && v[99] == 1'b1, "read -23")
    // A missing entry reads the element type's default ('x for logic).
    v = book[6];
    `CHECK($isunknown(v) && v === {100{1'bx}}, "missing reads x")
    book.delete(-23);
    `CHECK(book.num() == 19 && !book.exists(-23), "delete")
    `CHECK(book.first(key) == 1 && key == -30, "first")
    `CHECK(book.next(key) == 1 && key == -16, "next skips deleted")
    `CHECK(book.last(key) == 1 && key == 103, "last")
    `CHECK(book.prev(key) == 1 && key == 96, "prev")
    book[-23] = 100'hA_5A5A_5A5A_5A5A_5A5A_5A5A_5A5A;
    `CHECK(book[-23][99:96] == 4'hA, "reinsert")
    local_copy(n, v);
    `CHECK(n == 1000 && v == {100{1'b1}} && book.num() == 20, "copy is a copy")
    summed[5] = 'z;
    `CHECK(summed[5] === {100{1'bz}}, "z element kept")
    wait (method_done);
    if (failures == 0) $display("PASS");
    $finish;
  end

  // An array method (sum) the wide layout does not run: in its own process,
  // so the one above compiles (the array it uses stays in the reference
  // format).
  initial begin
    for (int i = 0; i < 10; i++) other[i] = 100'(i) << 70;
    `CHECK(other.sum() == (100'd45 << 70), "sum")
    method_done = 1;
  end
endmodule
`undef CHECK

// ==== sv_associative_invalid_index ====
// IEEE 1800-2023 7.8.6, Table 7-1: a read of a nonexistent associative-array
// entry, or with an index holding x or z bits, returns the element type's
// nonexistent-entry value ('x for a 4-state integral element, '0 for a
// 2-state one, an enumeration's base type's, 0.0, ""), with a warning; a
// user `default:` is returned instead (7.9.11); a write with such an index
// is ignored. Module, automatic, class-property and string arrays.
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
class sv_associative_invalid_index_holder;
  logic [7:0] values[bit [3:0]];
endclass

module sv_associative_invalid_index;
  typedef enum logic [1:0] { L0, L1 } logic_e;
  typedef enum bit [1:0] { B0, B1 } bit_e;
  typedef struct packed { logic [3:0] x; } packed_t;
  logic [7:0] four[int];
  bit [7:0] two[int];
  logic [7:0] keyed[logic [3:0]];
  logic_e logic_enum[int];
  bit_e bit_enum[int];
  packed_t packed_values[int];
  real reals[int];
  string texts[int];
  string by_text[string];
  int defaulted[int] = '{default: 7};
  logic [3:0] counted[int];
  logic [3:0] unknown;
  int failures;
  sv_associative_invalid_index_holder holder = new;

  initial begin
    automatic logic [7:0] local_values[int];
    keyed[1] = 5;
    unknown = 4'b1x0z;
    `CHECK("4-state missing", four[3] === 8'bx)
    `CHECK("2-state missing", two[3] === 8'd0)
    `CHECK("4-state enumeration missing", logic_enum[0] === 2'bx)
    `CHECK("2-state enumeration missing", bit_enum[0] === 2'd0)
    `CHECK("packed structure missing", packed_values[0] === 4'bx)
    `CHECK("real missing", reals[0] == 0.0)
    `CHECK("string missing", texts[0] == "")
    `CHECK("string-keyed missing", by_text["none"] == "")
    `CHECK("user default", defaulted[4] == 7)
    `CHECK("automatic missing", local_values[2] === 8'bx)
    `CHECK("class property missing", holder.values[2] === 8'bx)
    `CHECK("unknown index read", keyed[unknown] === 8'bx)
    keyed[unknown] = 9;
    `CHECK("unknown index write ignored", keyed.num() == 1 && keyed[1] == 5)
    counted[1]++;
    `CHECK("allocated by increment", counted.num() == 1 && counted[1] === 4'bx)
    `CHECK("reads allocate nothing", four.num() == 0 && texts.num() == 0)
    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule
`undef CHECK

// ==== sv_bits_type_parameter_bounds ====
// IEEE 1800-2023 20.6.2: $bits of a data type is the number of bits of that
// type; packed bounds that name a parameter or localparam of the enclosing
// module or class take its value in each specialization (7.4.1, 8.25).
// Expected values are from the LRM; not yet verified on a commercial
// simulator.
class bits_owner;
  localparam int W0 = 6;
  function int width();
    logic [W0-1:0] v;
    return $bits(v) + 100 * $bits(logic [W0-1:0]);
  endfunction
endclass

class bits_param #(int N = 5);
  localparam int W = N + 1;
  function int width();
    return $bits(logic [N-1:0]);
  endfunction
  function int nested();
    return $bits(bit [1:0][W-1:0]);
  endfunction
endclass

module bits_module #(parameter int N = 5);
  localparam int K = N - 2;
  int width;
  initial width = $bits(logic [N-1:0]) + 100 * $bits(reg [0:K-1]);
endmodule

module sv_bits_type_parameter_bounds;
  localparam int M = 7;
  localparam int B = $bits(logic [M-1:0]);
  bits_module #(9) wide();
  bits_module narrow();

  initial begin
    static bits_owner owner = new;
    static bits_param #(9) nine = new;
    static bits_param defaulted = new;
    #1;
    if ($bits(logic [6:0]) != 7)
      $fatal(1, "$bits of a literal-bounded type: %0d", $bits(logic [6:0]));
    if ($bits(logic [M-1:0]) != 7)
      $fatal(1, "$bits of a localparam-bounded type: %0d",
        $bits(logic [M-1:0]));
    if ($bits(logic [1:0][M-1:0]) != 14)
      $fatal(1, "$bits of a two-dimension type: %0d",
        $bits(logic [1:0][M-1:0]));
    if ($bits(bit [0:M]) != 8)
      $fatal(1, "$bits of an ascending type: %0d", $bits(bit [0:M]));
    if (B != 7)
      $fatal(1, "$bits of a type in a constant expression: %0d", B);
    if (owner.width() != 606)
      $fatal(1, "$bits of a class-localparam-bounded type: %0d",
        owner.width());
    if (nine.width() != 9 || nine.nested() != 20)
      $fatal(1, "$bits in bits_param #(9): %0d %0d", nine.width(),
        nine.nested());
    if (defaulted.width() != 5 || defaulted.nested() != 12)
      $fatal(1, "$bits in bits_param #(5): %0d %0d", defaulted.width(),
        defaulted.nested());
    if (wide.width != 709)
      $fatal(1, "$bits in bits_module #(9): %0d", wide.width);
    if (narrow.width != 305)
      $fatal(1, "$bits in bits_module #(5): %0d", narrow.width);
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_block_wildcard_import_scope_batch58 ====
`define B58_IMPORT_SOURCE_ORDER_ALIAS imported_p
package b58_block_scope_pkg;
  parameter int imported_p = 7;
  parameter int local_override = 99;
  typedef logic [3:0] nibble_t;
  nibble_t imported_v = 0;

  task automatic set_value(input nibble_t value);
    imported_v = value;
  endtask
  function automatic int get_value();
    return imported_v;
  endfunction
endpackage

module b58_block_wildcard_import_scope;
  localparam int imported_p = 100;
  logic [7:0] imported_v;

  initial begin : local_scope
    static int before_import = imported_p;
    import b58_block_scope_pkg::*;
    nibble_t local_word;
    int local_override;

    local_override = 21;
    local_word = 4'd2;
    imported_v = 8'd2;
    set_value(local_word);
    if (before_import == 100 && `B58_IMPORT_SOURCE_ORDER_ALIAS == 7
        && $bits(imported_v) == 4
        && imported_v == 2 && get_value() == 2 && local_override == 21)
      $display("PASS");
    else
      $fatal(1, "block wildcard import or local shadowing failed");
  end
endmodule
`undef B58_IMPORT_SOURCE_ORDER_ALIAS

// ==== sv_builtin_method_signed ====
// IEEE 1800-2023 11.8.1: an expression's signedness comes from its
// operands, and a built-in method's value has the type its clause
// declares: int for a mailbox's num, try_get, try_peek and try_put (15.4),
// a semaphore's try_get (15.3.4), a string's len, compare and icompare
// (6.16), an enumeration's num (6.19.5.6), an array's size, num and exists
// (7.5.2, 7.9) and an associative array's traversal functions (7.9.4); byte
// for getc and a string's element and integer for atoi (6.16, Table 6-9).
// These are signed (6.11), so a negative result compares, prints and takes
// part in arithmetic as negative, and $bits of such a call is its type's
// width (20.6.2).
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
module sv_builtin_method_signed;
  typedef enum { RED, GREEN, BLUE } color_t;
  mailbox box = new;
  mailbox #(int) ints = new(1);
  semaphore sem = new(0);
  string text = "ab";
  string other = "b";
  string high = "a\xff";
  byte character;
  int code;
  int sizes [] = new[2];
  int table_ [int];
  color_t color;
  real value;
  int index;
  int failures;

  initial begin
    box.put(5);
    `CHECK("try_peek of another type is negative", box.try_peek(value) < 0)
    `CHECK("try_peek of another type is not positive", !(box.try_peek(value) > 0))
    `CHECK("try_get of another type plus one", box.try_get(value) + 1 == 0)
    `CHECK("mailbox num arithmetic", box.num() - 2 < 0)
    `CHECK("mailbox try_put", ints.try_put(1) - 2 == -1)
    `CHECK("semaphore try_get", sem.try_get(1) - 1 == -1)
    `CHECK("string len", text.len() - 3 == -1)
    `CHECK("string len prints negative", $sformatf("%0d", text.len() - 3) == "-1")
    `CHECK("string len in a conditional", (text.len() > 0 ? text.len() - 3 : 0) < 0)
    `CHECK("string compare", text.compare(other) < 0)
    `CHECK("string getc", text.getc(5) - 1 == -1)
    `CHECK("string atoi", text.atoi() - 1 == -1)
    `CHECK("enumeration num", color.num() - 4 == -1)
    `CHECK("array size", sizes.size() - 3 == -1)
    `CHECK("associative num", table_.num() - 1 == -1)
    `CHECK("associative exists", table_.exists(3) - 1 == -1)
    `CHECK("associative first", table_.first(index) - 1 == -1)
    `CHECK("bits of try_peek", $bits(box.try_peek(value)) == 32)
    `CHECK("bits of mailbox num", $bits(box.num()) == 32)
    `CHECK("bits of semaphore try_get", $bits(sem.try_get(1)) == 32)
    `CHECK("bits of len", $bits(text.len()) == 32)
    `CHECK("bits of getc", $bits(high.getc(1)) == 8)
    `CHECK("bits of a string element", $bits(high[1]) == 8)
    `CHECK("getc byte", high.getc(1) == -1 && high.getc(1) + 0 == -1)
    `CHECK("getc prints signed", $sformatf("%0d", high.getc(1)) == "-1")
    `CHECK("string element byte", high[1] == -1 && high[1] + 1 == 0)
    code = high.getc(1);
    character = high[0];
    `CHECK("getc into int", code == -1)
    `CHECK("string element into byte", character == 8'sd97)
    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule
`undef CHECK

// ==== sv_child_instance_rules ====
// IEEE 1800-2023 23.10, 25.10, 27.5: an instance below the root is checked
// with its own parameters, interface ports and generate blocks. Legal there:
// a size cast by a class parameter (6.24.1); a part-select of an unpacked
// array member by its own ascending range (7.4.5, 7.4.6); a packed type
// built from an interface instance's parameters (25.10), whose layout at
// the interface's default parameters would be empty; an implicit enum value
// following a sized literal that is negative as an int (6.19); a parameter
// of an interface port (25.10); and a part-select in a generate arm, without
// a block of its own, that the instance leaves out (27.5). A function called
// by another function of its interface reads that instance's parameter (25.7).
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
interface sizes_if #(parameter int N = 0) ();
  typedef logic [$clog2(N)-1:0] index_t;
  typedef union packed {
    logic [$bits(index_t)+2-1:0] raw;
    struct packed {
      index_t index;
      logic [1:0] tag;
    } fields;
  } address_t;
endinterface

interface width_if #(parameter int W = 4) ();
  logic [W-1:0] data;
  function int own_width(); return W; endfunction
  function int twice_width(); return own_width() * 2; endfunction
endinterface

class shifter #(parameter int W = 8);
  bit [W-1:0] value;
  task run;
    value = W'(4);
  endtask
endclass

module child #(parameter bit ASCENDING = 1) (width_if port);
  typedef struct { logic [31:0] items[0:3]; } holder_t;
  typedef enum { LOW = 32'hdeadbeef, HIGH } style_t;
  localparam int PORT_WIDTH = port.W;
  sizes_if #(16) sizes();
  typedef sizes.address_t address_t;
  holder_t holder;
  address_t address;
  shifter #(12) shift = new;
  logic [7:0] bits;
  logic [3:0] part;
  int failures;

  if (ASCENDING)
    initial part = 4'd5;
  else
    initial part = bits[0:3];

  initial begin
    #1;
    holder.items[1:3] = '{32'd4, 32'd3, 32'd2};
    `CHECK("ascending unpacked part-select", holder.items[1] == 4
      && holder.items[3] == 2)
    shift.run();
    `CHECK("class parameter size cast", shift.value == 4
      && $bits(shift.value) == 12)
    address.fields.index = 4'd9;
    `CHECK("interface-parameter layout", $bits(address_t) == 6
      && address.raw[5:2] == 9)
    `CHECK("implicit enum value", HIGH == 32'hdeadbef0)
    `CHECK("interface port parameter", PORT_WIDTH == 6)
    `CHECK("generate arm left out", part == 5)
    `CHECK("a nested call reads its instance's parameter", port.twice_width() == 12)
    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule

module sv_child_instance_rules;
  width_if #(6) bus();
  child u(bus);
endmodule
`undef CHECK

// ==== sv_class_construction_in_methods ====
// IEEE 1800-2017 8.7: `new` inside class methods (a singleton built by a
// static function) and property initializers that are not literals, run
// after the base constructor; 8.9: a static class-handle property
// initialized by `new`; 8.25: a parameterized class named without actuals
// is its default specialization; 13.3: a class task with a delay called
// from a package task; 6.19: an enumeration literal of a typedef declared
// outside the class as a property initializer.
typedef enum bit [4:0] { FIRST = 1, SECOND } level_t;

package sv_construction_runner;
  class root;
    static root single;
    int runs;
    static function root get();
      if (single == null) single = new;
      return single;
    endfunction
    task run(int amount);
      #5;
      runs += amount;
    endtask
  endclass

  task run_twice();
    root top;
    top = root::get();
    top.run(1);
    top = root::get();
    top.run(2);
  endtask
endpackage

module sv_class_construction_in_methods;
  import sv_construction_runner::*;

  class counter;
    int value;
    function new(int start);
      value = start;
    endfunction
  endclass

  class holder;
    static counter shared = new(7);
    level_t level = SECOND;
    int doubled = 2 * 21;
  endclass

  class box #(type T = int);
    typedef box default_box;
    T content;
    function default_box make_default();
      default_box made = new;
      return made;
    endfunction
  endclass

  holder first, second;
  box #(bit) small_box;
  box made_box;
  int failures;

  initial begin
    first = new;
    second = new;
    if (holder::shared == null || holder::shared.value != 7) failures++;
    if (first.level != SECOND || first.doubled != 42) failures++;
    if (first.shared != second.shared) failures++;

    small_box = new;
    made_box = small_box.make_default();
    if (made_box == null || $bits(made_box.content) != 32) failures++;

    run_twice();
    if (root::get().runs != 3 || $time != 10) failures++;

    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule


// ==== sv_class_handle_fixed_array_range_index_20261015 ====
class RangeIndexLeaf;
  int marker;
  function new(input int initial_marker);
    marker = initial_marker;
  endfunction
endclass

class RangeIndexOwner;
  RangeIndexLeaf ascending[4:7];
  RangeIndexLeaf descending[7:4];
  int receiver_calls;
  int ascending_index_calls;
  int descending_index_calls;
  int rhs_calls;

  function RangeIndexOwner receiver_step();
    receiver_calls = receiver_calls + 1;
    return this;
  endfunction

  function int ascending_index_step();
    ascending_index_calls = ascending_index_calls + 1;
    return 6;
  endfunction

  function int descending_index_step();
    descending_index_calls = descending_index_calls + 1;
    return 5;
  endfunction

  function RangeIndexLeaf value_step();
    rhs_calls = rhs_calls + 1;
    return new(99);
  endfunction

  function new();
    ascending[4] = new(40);
    ascending[5] = new(50);
    ascending[6] = new(60);
    ascending[7] = new(70);
    descending[7] = new(70);
    descending[6] = new(60);
    descending[5] = new(50);
    descending[4] = new(40);
  endfunction

  function bit check_ranges();
    RangeIndexLeaf selected;
    receiver_calls = 0;
    ascending_index_calls = 0;
    descending_index_calls = 0;
    rhs_calls = 0;
    receiver_step().ascending[ascending_index_step()] = value_step();
    if (receiver_calls !== 1 || ascending_index_calls !== 1
        || descending_index_calls !== 0 || rhs_calls !== 1)
      return 0;
    selected = ascending[6];
    if (selected == null || selected.marker !== 99) return 0;
    selected = ascending[4];
    if (selected == null || selected.marker !== 40) return 0;
    selected = ascending[5];
    if (selected == null || selected.marker !== 50) return 0;
    selected = ascending[7];
    if (selected == null || selected.marker !== 70) return 0;

    receiver_calls = 0;
    ascending_index_calls = 0;
    descending_index_calls = 0;
    rhs_calls = 0;
    receiver_step().descending[descending_index_step()] = value_step();
    if (receiver_calls !== 1 || ascending_index_calls !== 0
        || descending_index_calls !== 1 || rhs_calls !== 1)
      return 0;
    selected = descending[5];
    if (selected == null || selected.marker !== 99) return 0;
    selected = descending[7];
    if (selected == null || selected.marker !== 70) return 0;
    selected = descending[6];
    if (selected == null || selected.marker !== 60) return 0;
    selected = descending[4];
    return selected != null && selected.marker === 40;
  endfunction
endclass

module sv_class_handle_fixed_array_range_index_20261015;
  RangeIndexOwner dut;
  initial begin
    dut = new;
    if (!dut.check_ranges()) $fatal(1, "fixed array range index mapping");
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_class_handle_fixed_array_wide_index_invalid_20261015 ====
class WideIndexLeaf;
  int marker;
  function new(input int initial_marker);
    marker = initial_marker;
  endfunction
endclass

class WideIndexOwner;
  WideIndexLeaf entries[4];
  logic [64:0] source_index;
  int receiver_calls;
  int index_calls;
  int rhs_calls;

  function WideIndexOwner receiver_step();
    receiver_calls = receiver_calls + 1;
    return this;
  endfunction

  function logic [64:0] index_step();
    index_calls = index_calls + 1;
    return source_index;
  endfunction

  function WideIndexLeaf value_step();
    rhs_calls = rhs_calls + 1;
    return new(99);
  endfunction

  function bit write_invalid(input logic [64:0] candidate_index);
    WideIndexLeaf selected;
    source_index = candidate_index;
    receiver_calls = 0;
    index_calls = 0;
    rhs_calls = 0;
    receiver_step().entries[index_step()] = value_step();
    if (receiver_calls !== 1 || index_calls !== 1 || rhs_calls !== 1)
      return 0;
    selected = entries[0];
    if (selected == null || selected.marker !== 10) return 0;
    selected = entries[1];
    if (selected == null || selected.marker !== 20) return 0;
    selected = entries[2];
    if (selected == null || selected.marker !== 30) return 0;
    selected = entries[3];
    if (selected == null || selected.marker !== 40) return 0;
    selected = entries[{1'bx, 64'b0}];
    if (selected != null) return 0;
    selected = entries[{1'b1, 64'b0}];
    return selected == null;
  endfunction

  function bit check_invalid_indices();
    entries[0] = new(10);
    entries[1] = new(20);
    entries[2] = new(30);
    entries[3] = new(40);
    return write_invalid({1'bx, 64'b0})
        && write_invalid({1'b1, 64'b0});
  endfunction
endclass

module sv_class_handle_fixed_array_wide_index_invalid_20261015;
  WideIndexOwner dut;
  initial begin
    dut = new;
    if (!dut.check_invalid_indices()) $fatal(1, "wide invalid index write");
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_class_handle_multidim_index_batch57 ====
class b57_multidim_leaf;
  int value;
  function new(input int initial_value);
    value = initial_value;
  endfunction
endclass

class b57_multidim_owner;
  b57_multidim_leaf items[2:3][5:3];
  int row_calls;
  int column_calls;
  int rhs_calls;
  logic [31:0] unknown_index;
  b57_multidim_leaf replacement;

  function int selected_row();
    row_calls = row_calls + 1;
    return 3;
  endfunction

  function int selected_column();
    column_calls = column_calls + 1;
    return 4;
  endfunction

  function int selected_invalid_row();
    row_calls = row_calls + 1;
    return 1;
  endfunction

  function b57_multidim_leaf selected_rhs();
    rhs_calls = rhs_calls + 1;
    return replacement;
  endfunction

  function new();
    int i;
    int j;
    replacement = new(909);
    for (i = 2; i <= 3; i = i + 1) begin
      for (j = 5; j >= 3; j = j - 1) begin
        items[i][j] = new((i * 100) + j);
      end
    end
  endfunction

  task check();
    b57_multidim_leaf selected;
    int visits;
    visits = 0;
    foreach (items[i, j]) begin
      selected = items[i][j];
      if (selected.value != (i * 100) + j)
        $fatal(1, "foreach multidimensional class handle read");
      visits = visits + 1;
    end
    if (visits != 6) $fatal(1, "foreach visit count");
    selected = items[2][5];
    if (selected.value != 205) $fatal(1, "row-major first cell");
    selected = items[2][4];
    if (selected.value != 204) $fatal(1, "row-major second cell");
    selected = items[2][3];
    if (selected.value != 203) $fatal(1, "row-major third cell");
    selected = items[3][5];
    if (selected.value != 305) $fatal(1, "row-major fourth cell");
    selected = items[3][4];
    if (selected.value != 304) $fatal(1, "row-major fifth cell");
    selected = items[3][3];
    if (selected.value != 303) $fatal(1, "row-major sixth cell");

    selected = items[selected_row()][selected_column()];
    if (selected.value != 304 || row_calls != 1 || column_calls != 1)
      $fatal(1, "read indices must be evaluated once");
    items[selected_row()][selected_column()] = new(777);
    if (row_calls != 2 || column_calls != 2)
      $fatal(1, "write indices must be evaluated once");
    selected = items[3][4];
    if (selected.value != 777) $fatal(1, "multidimensional write");

    selected = items[1][4];
    if (selected != null) $fatal(1, "out-of-range read returns null");
    selected = items[1][5];
    if (selected != null) $fatal(1, "invalid row must not alias a valid offset");
    selected = items[1][2];
    if (selected != null) $fatal(1, "invalid dimensions must not alias offset zero");
    selected = items[-1][4];
    if (selected != null) $fatal(1, "negative read index returns null");
    selected = items[2][6];
    if (selected != null) $fatal(1, "out-of-range column read returns null");

    row_calls = 0;
    column_calls = 0;
    rhs_calls = 0;
    items[selected_invalid_row()][selected_column()] = selected_rhs();
    if (row_calls != 1 || column_calls != 1 || rhs_calls != 1)
      $fatal(1, "invalid write evaluates each index and RHS once");

    items[1][5] = new(901);
    items[1][2] = new(904);
    items[-1][4] = new(905);
    items[2][6] = new(906);
    unknown_index = 32'hxxxxxxxx;
    selected = items[unknown_index][4];
    if (selected != null) $fatal(1, "X-index read returns null");
    unknown_index = 32'hzzzzzzzz;
    selected = items[2][unknown_index];
    if (selected != null) $fatal(1, "Z-index read returns null");

    items[1][4] = new(901);
    unknown_index = 32'hxxxxxxxx;
    items[unknown_index][4] = new(902);
    unknown_index = 32'hzzzzzzzz;
    items[2][unknown_index] = new(903);
    foreach (items[i, j]) begin
      selected = items[i][j];
      if (i == 3 && j == 4) begin
        if (selected.value != 777) $fatal(1, "valid write remains");
      end else if (selected.value != (i * 100) + j) begin
        $fatal(1, "invalid write changed an array element");
      end
    end
  endtask
endclass

module b57_class_handle_multidim_index_batch57;
  b57_multidim_owner owner;
  initial begin
    owner = new();
    owner.check();
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_class_method_default_arguments_batch58_20261014 ====

class b58_default_argument_class;
  function integer sum3(integer x = 1, integer y = 2, integer z = 3);
    return x + y + z;
  endfunction
endclass

module sv_class_method_default_arguments_batch58_20261014;
  b58_default_argument_class object_handle = new;

  initial begin
    if (object_handle.sum3() !== 6) $fatal(1, "all defaults");
    if (object_handle.sum3(4) !== 9) $fatal(1, "trailing defaults");
    if (object_handle.sum3(4,) !== 9) $fatal(1, "trailing open actual");
    if (object_handle.sum3(4,,) !== 9) $fatal(1, "multiple open actuals");
    if (object_handle.sum3(4, 6) !== 13) $fatal(1, "last default");
    if (object_handle.sum3(4, 6,) !== 13) $fatal(1, "last open actual");
    if (object_handle.sum3(4,,8) !== 14) $fatal(1, "middle default");
    if (object_handle.sum3(4, 6, 8) !== 18) $fatal(1, "all explicit");
    if (object_handle.sum3(,6) !== 10) $fatal(1, "leading default");
    if (object_handle.sum3(,6,) !== 10) $fatal(1, "leading and trailing defaults");
    if (object_handle.sum3(,6,8) !== 15) $fatal(1, "leading default with explicit tail");
    if (object_handle.sum3(,,8) !== 11) $fatal(1, "first and middle defaults");
    if (object_handle.sum3(.z(8), .x(4)) !== 14) $fatal(1, "named out of order");
    if (object_handle.sum3(.y()) !== 6) $fatal(1, "named open default");
    $display("PASS");
  end
endmodule


// ==== sv_class_statements ====
// IEEE 1800-2017 13.4.1: class function methods called as statements and
// discarded with void'(); 8.9: a static property reached through an object
// handle; 11.4.12.2: string replication.
class counter_c1;
  static int shared = 24;
  int value;
  function void set(int v);
    value = v;
  endfunction
  function int get();
    return value;
  endfunction
  function int bump();
    value = value + 1;
    return value;
  endfunction
endclass

module sv_class_statements;
  counter_c1 a, b;
  string text;
  int failures = 0;

  initial begin
    a = new;
    b = new;
    a.set(5);
    void'(a.bump());
    if (a.get() != 6) begin
      $display("FAIL: method statements value=%0d", a.get());
      failures++;
    end
    a.shared = 12;
    if (b.shared != 12 || counter_c1::shared != 12) begin
      $display("FAIL: static property through a handle");
      failures++;
    end
    text = {3{"ab"}};
    if (text != "ababab") begin
      $display("FAIL: string replication %s", text);
      failures++;
    end
    if (failures == 0)
      $display("PASS");
    $finish;
  end
endmodule


// ==== sv_compilation_unit_declarations ====
// IEEE 1800-2017 3.12.1: parameters, typedefs, variables and functions
// declared in the compilation-unit scope are visible to later design units.
parameter int WIDTH = 8;
localparam int DEPTH = WIDTH * 2;
typedef logic [WIDTH-1:0] word_t;
typedef struct packed { logic [3:0] hi; logic [3:0] lo; } pair_t;
typedef enum logic [1:0] { IDLE, RUN, DONE } state_t;
typedef struct fwd_t;
typedef struct packed { logic [1:0] tag_c2; } fwd_t;
int shared_counter = 5;

function automatic int twice(int x);
  return 2 * x;
endfunction

module cu_helper(output word_t value);
  assign value = word_t'(DEPTH);
endmodule

module sv_compilation_unit;
  word_t w;
  pair_t p;
  fwd_t f;
  state_t s = RUN;
  int failures = 0;
  cu_helper helper(.value(w));

  initial begin
    #1;
    p = 8'hA5;
    f = 2'b10;
    if (w !== 8'd16) begin
      $display("FAIL: parameter through port w=%0d", w);
      failures++;
    end
    if (p.hi !== 4'hA || p.lo !== 4'h5) begin
      $display("FAIL: packed struct typedef");
      failures++;
    end
    if (f.tag_c2 !== 2'b10) begin
      $display("FAIL: forward typedef");
      failures++;
    end
    if (s != RUN || $bits(word_t) != 8) begin
      $display("FAIL: enum typedef");
      failures++;
    end
    shared_counter++;
    if (shared_counter != 6) begin
      $display("FAIL: compilation-unit variable %0d", shared_counter);
      failures++;
    end
    if (twice(DEPTH) != 32) begin
      $display("FAIL: compilation-unit function");
      failures++;
    end
    if (failures == 0)
      $display("PASS");
    $finish;
  end
endmodule


// ==== sv_constraint_shadowed_members ====
// IEEE 1800-2023 8.14, 8.15, 18.5, 18.7: a derived class's rand property
// hides a base class property of the same name only in the derived class's
// own code. A constraint declared in the base class constrains the base
// class's property (`x`, `this.x`), one in the derived class its own
// (`super.x` names the base's). A with-clause resolves names in the class
// of the handle randomize() is called through: `x` through a derived handle
// is the derived property, through a base handle the base one, and a name
// only the derived class declares is a calling-scope name through a base
// handle; `with (names)` binds only the listed names to the object. A path
// through a rand handle property (18.5.9) names the member visible in the
// handle property's class; so does randomize() called in a method, through
// `this`, or through an element of a handle array property, and `a.size`
// without parentheses is the array's size (7.10.2.1).
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
// A class of the compilation unit, randomized with paren-less size.
class unit_packet;
  rand int unsigned length;
  rand byte data[];
  constraint short_length { length inside {[1:4]}; }
endclass

module sv_constraint_shadowed_members;
  class base;
    rand bit [3:0] x;
    constraint in_base { x == 1; }
  endclass
  class derived extends base;
    rand bit [3:0] x;
    rand bit [3:0] y;
    constraint in_derived { x == 2; super.x < 4; }
  endclass
  class plain_base;
    rand bit [3:0] x;
  endclass
  class plain_derived extends plain_base;
    rand bit [3:0] x;
    rand bit [3:0] y;
  endclass

  class leaf_base;
    rand bit [3:0] m;
  endclass
  class leaf_derived extends leaf_base;
    rand bit [3:0] m;
  endclass
  class holder;
    rand leaf_base h;
    rand bit [3:0] k;
    rand leaf_base pair[2];
    function new();
      leaf_derived made = new;
      h = made;
      pair[0] = new;
      pair[1] = new;
    endfunction
    function int own_with();
      return randomize() with { k == 11; };
    endfunction
    function int this_with();
      return this.randomize() with { k == 12; };
    endfunction
  endclass

  derived d = new;
  holder c = new;
  leaf_derived view;
  unit_packet packet = new;
  base b;
  plain_derived pd = new;
  plain_base pb;
  bit [3:0] y = 9;
  int ok;
  int failures;

  initial begin
    b = d;
    pb = pd;
    ok = d.randomize();
    `CHECK("declared constraints", ok == 1 && d.x == 2 && b.x == 1)
    ok = pd.randomize() with { x == 7; this.y == 3; };
    `CHECK("with-clause through the derived handle", ok == 1 && pd.x == 7
      && pd.y == 3)
    ok = pb.randomize() with { x == 5; };
    `CHECK("with-clause through the base handle", ok == 1 && pb.x == 5)
    ok = pb.randomize() with { x == y; };
    `CHECK("derived-only name is a calling-scope name", ok == 1 && pb.x == 9)
    ok = pd.randomize() with (x) { x == y; };
    `CHECK("with (names): an unlisted name is a calling-scope name",
      ok == 1 && pd.x == 9)
    ok = c.randomize() with { h.m == 6; k == h.m + 1; };
    `CHECK("through a handle property", ok == 1 && c.h.m == 6 && c.k == 7)
    ok = c.randomize() with { this.h.m == 3; };
    `CHECK("through this and a handle property", ok == 1 && c.h.m == 3)
    ok = c.own_with();
    `CHECK("randomize() with in a method", ok == 1 && c.k == 11)
    ok = c.this_with();
    `CHECK("this.randomize() with in a method", ok == 1 && c.k == 12)
    ok = c.pair[1].randomize() with { m == 13; };
    `CHECK("an element of a handle array property", ok == 1
      && c.pair[1].m == 13)
    ok = packet.randomize() with { data.size == length; };
    `CHECK("paren-less size", ok == 1 && packet.data.size() == packet.length)
    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule
`undef CHECK

// ==== sv_declarations_and_calls ====
// IEEE 1800-2017 7.2: an unpacked structure variable local to a procedure,
// and bit- and part-selects of a structure member as assignment targets;
// 12.7.1: for loops with empty clauses; 12.7.2: a real repeat count rounds;
// 13.5.3: an omitted positional argument takes its default; 13.4.3: a
// formal hides a parameter of the same name in a constant function call;
// 6.7.1: a net of a user-defined type; 22.5.1: stringification keeps the
// spacing of its argument.
`define SV_DECL_PATH /usr/local/bin/
`define SV_DECL_STRING(x) `"x`"

module sv_declarations_and_calls;
  typedef struct { bit [3:0] enables; int count; } entry_t;
  typedef logic [7:0] byte_t;
  localparam width = 8;

  function automatic int combine(int high = 1, int low = 0);
    return (high << 16) | low;
  endfunction

  function [width-1:0] copy;
    input [width-1:0] width;
    copy = width;
  endfunction

  entry_t shared;
  wire byte_t typed_net;
  assign typed_net = 8'h5a;
  int i, loops, failures;

  initial begin
    entry_t local_entry;
    local_entry.enables = '0;
    local_entry.enables[0] = 1'b1;
    local_entry.enables[3:2] = 2'b11;
    local_entry.count = 5;
    shared = local_entry;
    shared.enables[1] = 1'b1;
    if (local_entry.enables != 4'b1101 || shared.enables != 4'b1111
        || shared.count != 5) failures++;

    i = 3;
    for (; i < 10; ++i) loops++;
    for (i = 0; i < 10;) i += 2;
    for (;;) begin loops++; if (loops == 10) break; end
    if (loops != 10 || i != 10) failures++;

    loops = 0;
    repeat (2.6) loops++;
    if (loops != 3) failures++;

    if (combine(, 2) != 32'h0001_0002 || combine(3) != 32'h0003_0000)
      failures++;
    if (copy(21) != 21) failures++;

    #1;
    if (typed_net != 8'h5a) failures++;
    if (`SV_DECL_STRING(`SV_DECL_PATH) != "/usr/local/bin/") failures++;

    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule
`undef SV_DECL_PATH
`undef SV_DECL_STRING

// ==== sv_enum_method_receivers ====
// IEEE 1800-2023 6.19.5, 13.4.1: enumeration methods on every receiver form
// (a variable, a packed structure member, an unpacked array element and a
// class property), called with and without parentheses, and chained: the
// value next() or prev() returns has the receiver's enumeration type, so a
// further method applies to it, wrapping at the ends.
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
module sv_enum_method_receivers;
  typedef enum logic [2:0] { A = 1, B = 3, C = 6 } e_t;
  typedef struct packed { e_t m; } s_t;
  class holder;
    e_t p = C;
  endclass

  e_t e = B;
  s_t s;
  e_t items [2];
  holder h = new;
  int failures;

  initial begin
    s.m = C;
    items[1] = A;
    `CHECK("parenthesis-free", e.first == A && e.last == C && e.num == 3
      && e.next == C && e.prev == A && e.name == "B")
    `CHECK("called", e.first() == A && e.num() == 3 && e.next(2) == A
      && e.name() == "B")
    `CHECK("structure member", s.m.name == "C" && s.m.next == A)
    `CHECK("array element", items[1].name() == "A" && items[1].prev() == C)
    `CHECK("class property", h.p.name() == "C" && h.p.next(1) == A
      && h.p.next(2) == B)
    `CHECK("chained on a variable", e.next(1).next(1) == A
      && e.next(1).num() == 3)
    `CHECK("chained on a class property", h.p.next(1).next(1) == B
      && h.p.next().next() == B && h.p.prev().name() == "B")
    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule
`undef CHECK

// ==== sv_enum_methods ====
// IEEE 1800-2017 6.19.5: enumeration methods first, last, next(N),
// prev(N), num and name, with or without parentheses, on typedef and
// anonymous enumerations; 6.19.2: literal ranges name[N] and name[N:M];
// 6.19: a type-name base with a packed dimension; 8.23: enumeration
// literals declared in a class are class constants; 11.4.11: a conditional
// with an unsigned alternative is unsigned.
class palette;
  typedef enum logic [2:0] { RED = 1, GREEN = 3, BLUE } color_t;
  enum integer { LOW = 10, HIGH } level;
  color_t color;
  function new();
    color = GREEN;
    level = HIGH;
  endfunction
endclass

module sv_enum_methods;
  typedef enum logic [2:0] { A = 1, B = 3, C = 6 } abc_t;
  typedef bit bit_t;
  abc_t e;
  enum bit [15:0] { X = 65535, Y = 65534, Z = 65533 } eu;
  enum { ADD = 10, SUB[3], JMP[6:8] } op;
  enum bit_t [7:0] { W0, W1 } wide;
  enum shortint { S1 = -1, S2 = -2 } es;
  int unsigned u = 10;
  int failures = 0;
  palette p;

  task check(input [63:0] got, input [63:0] expected, input string what);
    if (got !== expected) begin
      $display("FAIL %s: got %h expected %h", what, got, expected);
      failures++;
    end
  endtask

  initial begin
    int z;
    e = B;
    check(e.first, A, "first");
    check(e.last(), C, "last");
    check(e.next, C, "next");
    check(e.next(2), A, "next wraps");
    check(e.prev(), A, "prev");
    check(e.num, 3, "num");
    if (e.name != "B") begin
      $display("FAIL name");
      failures++;
    end
    e = abc_t'(2);
    if (e.name() != "") begin
      $display("FAIL name of a non-member");
      failures++;
    end
    eu = Y;
    check(eu.next, Z, "anonymous next");
    check(eu.num(), 3, "anonymous num");
    check(SUB0, 11, "literal range start");
    check(SUB2, 13, "literal range end");
    check(JMP8, 16, "literal range bounds");
    check(op.num, 7, "range literal count");
    check($bits(wide), 8, "type-name base with a dimension");
    es = S2;
    z = u ? es.first : u;
    check(z, 65535, "unsigned conditional alternative");
    p = new;
    check(p.color, palette::GREEN, "class enum literal in a method");
    check(p.level, 11, "class anonymous enum literal");
    check(p.BLUE, 4, "class enum literal through a handle");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_for_assigns_loop_variable ====
// IEEE 1800-2023 12.7.1: the variable a for statement declares is an
// ordinary variable of the loop, so the body may assign it; the next test of
// the condition sees the assigned value. Covered forms: a blocking
// assignment, an operator assignment and an increment statement, one in a
// nested block, one in a case item, a loop with a delay and two variables,
// and a loop in an automatic function.
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
module sv_for_assigns_loop_variable;
  int failures;

  function automatic int skipping(int limit);
    int count = 0;
    for (int i = 0; i < limit; i++) begin
      count++;
      case (i)
        1: i = i + 2;
        default: ;
      endcase
    end
    return count;
  endfunction

  initial begin
    int jumped, stepped, nested, timed;
    for (int i = 0; i < 10; i++) begin
      jumped++;
      if (i == 2) i = 7;
    end
    `CHECK("blocking assignment", jumped == 5)
    for (int i = 0; i < 8; i++) begin
      stepped++;
      i++;
    end
    `CHECK("increment statement", stepped == 4)
    for (int i = 0; i < 6; i++) begin
      begin
        automatic int seen = i;
        if (seen == 1) i += 3;
      end
      nested++;
    end
    `CHECK("operator assignment in a nested block", nested == 3)
    for (int i = 0, j = 10; i < j; i++, j--) begin
      #1 timed++;
      if (timed == 2) j = 3;
    end
    `CHECK("second variable with a delay", timed == 2 && $time == 2)
    `CHECK("case item in a function", skipping(6) == 4)
    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule
`undef CHECK

// ==== sv_local_queue_output_index_20261013 ====
// IEEE 1800-2017 7.4.6 and 7.10.1: local queue writes at size append;
// invalid sequence writes and writes beyond a bounded queue are ignored.
class local_queue_item;
  int value;
endclass

module sv_local_queue_output_index;
  task automatic create_item(output local_queue_item item);
    item = new;
    item.value = 42;
  endtask

  initial begin
    local_queue_item items[$];
    int values[$];
    int bounded[$:0];
    int dynamic_values[];
    logic [127:0] wide_values[$];
    int long_index_values[$];
    longint index_value;
    static logic [31:0] unknown_index = 'x;

    create_item(items[0]);
    if (items.size() != 1 || items[0].value != 42)
      $fatal(1, "output copy did not append to a local queue");
    values[0] = 7;
    values[1] = 9;
    values[-1] = 1;
    values[3] = 2;
    values[unknown_index] = 3;
    if (values.size() != 2 || values[0] != 7 || values[1] != 9)
      $fatal(1, "local queue indexed write rules differ");
    bounded[0] = 11;
    bounded[1] = 12;
    if (bounded.size() != 1 || bounded[0] != 11)
      $fatal(1, "local queue append exceeded its declared bound");
    dynamic_values = new[1];
    dynamic_values[0] = 13;
    dynamic_values[1] = 14;
    dynamic_values[-1] = 15;
    if (dynamic_values.size() != 1 || dynamic_values[0] != 13)
      $fatal(1, "invalid dynamic-array write changed its value");
    wide_values[0] = 128'h12345678_9abcdef0_13579bdf_2468ace0;
    wide_values[unknown_index] = '0;
    if (wide_values.size() != 1
        || wide_values[0] != 128'h12345678_9abcdef0_13579bdf_2468ace0)
      $fatal(1, "wide queue indexed write rules differ");
    index_value = 0;
    long_index_values[index_value] = 19;
    index_value = -1;
    long_index_values[index_value] = 20;
    index_value = 64'h100000000;
    long_index_values[index_value] = 21;
    if (long_index_values.size() != 1 || long_index_values[0] != 19)
      $fatal(1, "long index queue write rules differ");
    $display("PASS");
  end
endmodule
