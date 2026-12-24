// fsim: top=sv_sparse_fixed_shapes top=sv_statement_labels top=sv_std_class_names top=sv_stream_assign_widen top=sv_string_nonblocking_order top=sv_sync_method_contexts top=sv_sync_method_receivers top=sv_type_and_class_forms top=b59_typed_packed_pattern_context top=b59_typed_packed_pattern_edges top=sv_typedef_alias top=sv_typedef_packed_over_type_parameter top=sv_typedef_real_declarations top=sv_typedef_string_declarations top=sv_typeless_mailbox top=sv_typename_type_parameter top=sv_array_size_names std=2017
// SPDX-License-Identifier: Apache-2.0
// Topic file: 17 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== sv_sparse_fixed_shapes ====
// IEEE 1800-2023 7.4, 8.9, 10.9.1: fixed unpacked arrays far beyond any dense
// storage budget hold every element; only written elements take storage.
// Multidimensional arrays, string elements, `default:` and keyed
// initializers, class statics and module variables alike. Whole-array
// operations see every element (7.12, 11.4.11, 7.6), and an automatic array
// of that size is stored the same way.
class sv_sparse_fixed_shapes_store;
  static bit [7:0] grid [0:8191][0:8191];
  static string names [0:(1 << 24)];
  static int filled [0:(1 << 25) - 1] = '{default: 7};
  static int keyed [0:(1 << 25) - 1] = '{5: 50, 4'd8: 80, default: -1};
  static string labels [0:(1 << 24)] = '{3: "three", default: "none"};
endclass

module sv_sparse_fixed_shapes;
  bit [7:0] plane [0:8191][0:8191];
  logic [3:0] cube [0:1023][0:1023][0:63];
  string words [0:(1 << 24)];
  int big [0:(1 << 25) - 1];
  int other [0:(1 << 25) - 1];
  logic [3:0] left_side [0:(1 << 24) - 1];
  logic [3:0] right_side [0:(1 << 24) - 1];
  logic [3:0] chosen [0:(1 << 24) - 1];
  int found [$];
  int failures;
  logic sel_unknown;

  task automatic check(input string what, input int got, input int want);
    if (got != want) begin
      $display("FAIL %s: got %0d, want %0d", what, got, want);
      failures++;
    end
  endtask

  task automatic check_text(input string what, input string got,
                            input string want);
    if (got != want) begin
      $display("FAIL %s: got \"%s\", want \"%s\"", what, got, want);
      failures++;
    end
  endtask

  function automatic int automatic_sum(input int seed);
    int local_big [0:(1 << 26) - 1];
    local_big[seed] = seed * 3;
    return local_big.sum() + local_big[seed];
  endfunction

  initial begin
    sv_sparse_fixed_shapes_store::grid[3][4] = 8'h33;
    sv_sparse_fixed_shapes_store::grid[8191][8191] = 8'h99;
    check("class 2-D written", sv_sparse_fixed_shapes_store::grid[3][4], 'h33);
    check("class 2-D transposed", sv_sparse_fixed_shapes_store::grid[4][3], 0);
    check("class 2-D last", sv_sparse_fixed_shapes_store::grid[8191][8191], 'h99);

    sv_sparse_fixed_shapes_store::names[9] = "nine";
    check_text("class strings written", sv_sparse_fixed_shapes_store::names[9], "nine");
    check_text("class strings unwritten", sv_sparse_fixed_shapes_store::names[10], "");

    check("default initializer", sv_sparse_fixed_shapes_store::filled[3], 7);
    sv_sparse_fixed_shapes_store::filled[2] = 1;
    check("default initializer written", sv_sparse_fixed_shapes_store::filled[2], 1);
    sv_sparse_fixed_shapes_store::filled[2] = 7;
    check("default initializer rewritten", sv_sparse_fixed_shapes_store::filled[2], 7);

    check("keyed initializer key", sv_sparse_fixed_shapes_store::keyed[5], 50);
    check("keyed initializer unsigned key", sv_sparse_fixed_shapes_store::keyed[8], 80);
    check("keyed initializer default", sv_sparse_fixed_shapes_store::keyed[6], -1);
    check_text("keyed string key", sv_sparse_fixed_shapes_store::labels[3], "three");
    check_text("keyed string default", sv_sparse_fixed_shapes_store::labels[4], "none");

    plane[3][4] = 8'h44;
    check("module 2-D written", plane[3][4], 'h44);
    check("module 2-D unwritten", plane[4][3], 0);
    cube[1000][2][63] = 4'h5;
    check("module 3-D written", cube[1000][2][63], 5);
    if (cube[1000][2][62] !== 4'bxxxx) begin
      $display("FAIL module 3-D unwritten: %b", cube[1000][2][62]);
      failures++;
    end
    words[(1 << 24)] = "last";
    check_text("module strings written", words[(1 << 24)], "last");
    check_text("module strings unwritten", words[0], "");

    big[3] = 5;
    big[10] = -2;
    big[(1 << 25) - 1] = 9;
    check("size", $size(big), 1 << 25);
    check("sum", big.sum(), 12);
    check("sum with", big.sum() with (item + 1), 12 + (1 << 25));
    check("product", big.product(), 0);
    check("or", big.or(), 5 | -2 | 9);
    check("xor", big.xor(), 5 ^ -2 ^ 9);
    found = big.find_index with (item != 0);
    check("find_index count", found.size(), 3);
    check("find_index last", found[2], (1 << 25) - 1);
    found = big.find_first_index with (item == 0);
    check("find_first_index", found[0], 0);
    found = big.min();
    check("min", found[0], -2);
    found = big.max();
    check("max", found[0], 9);
    found = big.unique();
    check("unique", found.size(), 4);
    other = big;
    check("equal", other == big, 1);
    other[7] = 1;
    check("not equal", other != big, 1);
    big.reverse();
    check("reverse", big[(1 << 25) - 1 - 3], 5);
    big.sort();
    check("sort first", big[0], -2);
    check("sort last", big[(1 << 25) - 1], 9);
    big.rsort();
    check("rsort first", big[0], 9);
    check("rsort last", big[(1 << 25) - 1], -2);

    left_side[1] = 4'h3;
    left_side[2] = 4'h5;
    right_side[1] = 4'h3;
    right_side[2] = 4'h6;
    chosen = sel_unknown ? left_side : right_side;
    if (chosen[1] !== 4'h3 || chosen[2] !== 4'bxxxx
        || chosen[3] !== 4'bxxxx) begin
      $display("FAIL ambiguous select: %b %b %b", chosen[1], chosen[2],
        chosen[3]);
      failures++;
    end

    check("automatic array", automatic_sum(5), 30);
    if (failures == 0) $display("PASS");
  end
endmodule


// ==== sv_statement_labels ====
// IEEE 1800-2023 9.3.5: a label may precede any procedural statement. On a
// foreach loop, or a for loop that declares its variables, it names the
// loop's implicit block (12.7.1, 12.7.3); on any other statement it makes a
// named begin-end block around the statement. A labeled statement can be
// disabled like a named block (9.6.2), and a break in a foreach loop over
// several dimensions leaves the whole loop (12.8).
`define LABELED_FOREACH(a) mfl: foreach (a[i, j]) begin : mblk \
    static int mv = 0; mv++; end
module sv_statement_labels;
  int arr[3] = '{1, 2, 3};
  int a2[2][3];
  int n;
  int failures;
  string where;

  task automatic check(input string what, input int got, input int want);
    if (got != want) begin
      $display("FAIL %s: got %0d, want %0d", what, got, want);
      failures++;
    end
  endtask

  initial begin
    lbl: for (int k = 0; k < 3; k++) begin : lb
      static int w = 0;
      w = w + k;
    end
    check("labeled for", sv_statement_labels.lbl.lb.w, 3);

    fl: foreach (arr[i]) begin : blk
      static int v = 0;
      v += arr[i];
    end
    check("labeled foreach", sv_statement_labels.fl.blk.v, 6);

    st: where = $sformatf("%m");
    if (where != "sv_statement_labels.st") begin
      $display("FAIL labeled statement scope: %s", where);
      failures++;
    end

    lw: while (n < 5) begin
      n++;
      if (n == 2) disable lw;
    end
    check("disable labeled while", n, 2);

    lf: for (int q = 0; q < 10; q++) begin
      if (q == 3) disable lf;
      n++;
    end
    check("disable labeled for", n, 5);

    m2: foreach (a2[i, j]) begin : b2
      static int c = 0;
      c++;
      if (i == 1) break;
    end
    check("break labeled 2-D foreach", sv_statement_labels.m2.b2.c, 4);

    n = 0;
    foreach (a2[i, j]) begin
      n++;
      if (i == 1 && j == 1) break;
    end
    check("break 2-D foreach", n, 5);

    `LABELED_FOREACH(a2)
    check("labeled foreach from a macro", sv_statement_labels.mfl.mblk.mv, 6);

    // A for loop with several initializations is one implicit block that
    // declares every variable; they run in order, once (12.7.1).
    n = 0;
    ml: for (int x = 1, y = x + 4; x < y; x++, y--) begin : mb
      static int z = 0;
      z = z + y;
      n = n + 1;
    end
    check("multi-initializer for iterations", n, 2);
    check("multi-initializer for body", sv_statement_labels.ml.mb.z, 9);

    if (failures == 0) $display("PASS");
  end
endmodule
`undef LABELED_FOREACH

// ==== sv_std_class_names ====
// IEEE 1800-2023 26.7: the std package is wildcard imported into every
// compilation unit, so a type the design declares or imports under the name
// of a std class hides that class where it is visible, and nowhere else.
// process is no reserved word (Annex B): it names a std class and can be
// declared as any other identifier.
package sv_std_class_names_pkg;
  class mailbox;
    int items[$];
    function void put_user(int value);
      items.push_back(value);
    endfunction
    function int count();
      return items.size();
    endfunction
  endclass

  class process;
    static function int self();
      return 42;
    endfunction
  endclass
endpackage

// Design declarations hide std::semaphore, std::mailbox, std::process and
// std::randomize.
module sv_std_class_names_user;
  import sv_std_class_names_pkg::*;
  typedef int semaphore;
  semaphore counter = 5;
  mailbox box;
  int seen;
  int selfish;
  int bumped;

  // A subroutine of this name hides std::randomize (18.12).
  function automatic int randomize(input int value);
    return value + 1;
  endfunction

  initial begin
    box = new;
    box.put_user(3);
    box.put_user(4);
    seen = box.count();
    counter++;
    selfish = process::self();
    bumped = randomize(1);
  end
endmodule

class sv_std_class_names_holder #(int N = 0);
  static int n = N;
endclass

// A variable named process, and a value parameter named mailbox used as a
// parameter actual.
module sv_std_class_names_variable;
  localparam int mailbox = 3;
  int process;
  int held;

  initial begin
    process = 11;
    held = sv_std_class_names_holder #(mailbox)::n;
  end
endmodule

module sv_std_class_names;
  int failures;
  semaphore key = new(1);
  mailbox #(int) box = new;
  process handles[2];
  std::process qualified;

  sv_std_class_names_user user ();
  sv_std_class_names_variable variable ();

  task automatic check(input string what, input int got, input int want);
    if (got != want) begin
      $display("FAIL %s: got %0d, want %0d", what, got, want);
      failures++;
    end
  endtask

  initial begin
    int value;
    handles[0] = process::self();
    qualified = std::process::self();
    if (handles[0] != qualified) begin
      $display("FAIL process::self and std::process::self differ");
      failures++;
    end
    check("process status", handles[0].status(), process::RUNNING);
    check("std process state", std::process::FINISHED, 0);
    box.put(9);
    box.get(value);
    check("std mailbox", value, 9);
    key.get(1);
    key.put(1);
    check("std semaphore try_get", key.try_get(1), 1);
    #1;
    check("user typedef semaphore", user.counter, 6);
    check("user class mailbox", user.seen, 2);
    check("user class process", user.selfish, 42);
    check("user function randomize", user.bumped, 2);
    check("variable named process", variable.process, 11);
    check("value parameter named mailbox", variable.held, 3);
    if (failures == 0) $display("PASS");
  end
endmodule


// ==== sv_stream_assign_widen ====
// IEEE 1800-2023 11.4.14.3: a streaming concatenation assigned to a queue
// or dynamic array resizes it to the fewest elements as wide as the
// stream, and the stream is widened with zero bits on the right to fill
// the last element.
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
module sv_stream_assign_widen;
  bit source_bits[];
  int unsigned words[];
  byte bytes[$];
  int failures;

  initial begin
    source_bits = new[37];
    source_bits[0] = 1;
    source_bits[2] = 1;
    source_bits[5] = 1;
    source_bits[31] = 1;
    source_bits[36] = 1;
    words = {>>{source_bits}};
    `CHECK("left stream size", words.size() == 2)
    `CHECK("left stream words", words[0] == 32'ha4000001
      && words[1] == 32'h08000000)
    words = {<<{source_bits}};
    `CHECK("right stream words", words.size() == 2
      && words[0] == 32'h84000001 && words[1] == 32'h28000000)
    bytes = {>>{12'habc}};
    `CHECK("queue of bytes", bytes.size() == 2 && bytes[0] == 8'hab
      && bytes[1] == 8'hc0)
    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule
`undef CHECK

// ==== sv_string_nonblocking_order ====
// IEEE 1800-2023 10.4.2, 4.6 b), 4.9.4: a nonblocking write of a string
// variable takes its value in the NBA region, in execution order with the
// process's other nonblocking updates: the old value until then, the last
// of two writes wins, a right-hand side reads the value before the update,
// and a process woken by a packed update of the same region sees the
// string already written. Module variables from an initial and an always
// block, and array elements written from a task in a loop.
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
module sv_string_nonblocking_order;
  int failures;
  string s, t, u;
  string seen;
  logic flag, go;
  string names[3];

  always @(flag) seen = s;
  always @(posedge go) u <= {s, "!"};

  task automatic spell(input int count);
    string word;
    word = "";
    for (int i = 0; i < count; i++) begin
      word = {word, "x"};
      names[i] <= word;
    end
  endtask

  initial begin
    #10;
    spell(3);
    `CHECK("element old value", names[2] == "")
    #1;
    `CHECK("elements written in a loop", names[0] == "x" && names[2] == "xxx")
  end

  initial begin
    flag = 0;
    go = 0;
    s = "a";
    s <= "b";
    `CHECK("old value before the NBA region", s == "a")
    #0;
    `CHECK("old value after #0", s == "a")
    #1;
    `CHECK("new value", s == "b")
    s <= "c";
    s <= "d";
    t <= s;
    #1;
    `CHECK("last write wins", s == "d")
    `CHECK("right-hand side before the update", t == "b")
    s <= "e";
    flag <= 1;
    #1;
    `CHECK("woken process sees the string", seen == "e")
    go = 1;
    #1;
    `CHECK("always block's nonblocking write", u == "e!")
    #10;
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule
`undef CHECK

// ==== sv_sync_method_contexts ====
// A mailbox's and a semaphore's methods are functions of type int (IEEE
// 1800-2023 15.3, 15.4): their calls are operands of every integral
// expression form, a conditional's condition and arms (11.4.11), a
// concatenation and replication operand (11.4.12), a case selector and
// case item (12.5), a unary and binary operand, and an argument of
// $sformatf (21.3.3). A typeless mailbox's try_peek of another type is
// negative (15.4.8).
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
module sv_sync_method_contexts;
  mailbox #(int) box = new;
  mailbox any = new;
  semaphore sem = new(1);
  int failures;
  int value;
  int n;
  string s;
  bit [39:0] joined;
  real r;
  initial begin
    box.put(5);
    any.put(7);
    n = box.num() > 0 ? box.try_peek(value) : -1;
    `CHECK("conditional arm", n == 1)
    n = box.num() == 0 ? 2 : any.try_peek(r);
    `CHECK("negative conditional arm", n < 0)
    n = sem.try_get(1) ? 3 : 4;
    `CHECK("conditional condition", n == 3)
    n = sem.try_get(1) ? 3 : 4;
    `CHECK("conditional condition false", n == 4)
    sem.put(1);
    joined = {box.num(), 8'h0};
    `CHECK("concatenation", joined == 40'h100)
    `CHECK("concatenation width", $bits({box.num(), 8'h0}) == 40)
    `CHECK("replication", {2{box.num()}} == 64'h0000_0001_0000_0001)
    `CHECK("unary", -box.num() == -1 && ~box.num() == -2 && !box.num() == 0)
    `CHECK("binary", box.num() + any.num() == 2 && (box.num() << 3) == 8)
    `CHECK("negative binary", any.try_peek(r) + 1 <= 0)
    case (box.num())
      1: n = 10;
      default: n = 11;
    endcase
    `CHECK("case selector", n == 10)
    case (1)
      any.num(): n = 12;
      default: n = 13;
    endcase
    `CHECK("case item", n == 12)
    s = $sformatf("%0d/%0d/%0d", box.num(), sem.try_get(1), any.try_peek(r) < 0);
    `CHECK("sformatf arguments", s == "1/1/1")
    if (failures == 0) begin
      $display("PASS");
    end
  end
endmodule
`undef CHECK

// ==== sv_sync_method_receivers ====
// IEEE 1800-2023 15.3, 15.4, 13.4.1: semaphore and mailbox methods called
// as statements and in expressions, on a module variable, on a class
// property named in a method and through an object handle, and with the
// result of a function method discarded (void'); a user class whose
// methods are named put and get keeps its own methods.
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
module sv_sync_method_receivers;
  class user;
    int value;
    task put(int x);
      value = x;
    endtask
    function int get();
      return value + 1;
    endfunction
  endclass

  class holder;
    mailbox #(int) box = new;
    semaphore lock = new(1);
    task send(int x);
      box.put(x);
    endtask
    task take(output int x);
      lock.get();
      box.get(x);
      lock.put();
    endtask
  endclass

  semaphore keys = new(2);
  int failures;

  initial begin
    static user object = new;
    static holder link = new;
    int got;
    int ok;

    object.put(5);
    `CHECK("user class methods", object.get() == 6)
    keys.get(2);
    ok = keys.try_get(1);
    `CHECK("semaphore exhausted", ok == 0)
    keys.put(2);
    ok = keys.try_get();
    `CHECK("semaphore default key count", ok == 1)
    link.send(7);
    link.take(got);
    `CHECK("property receivers in methods", got == 7)
    link.box.put(8);
    link.box.get(got);
    `CHECK("property receiver through a handle", got == 8)
    ok = link.box.try_put(3);
    `CHECK("try_put through a handle", ok > 0 && link.box.num() == 1)
    void'(link.box.try_put(4));
    `CHECK("discarded try_put", link.box.num() == 2)
    void'(keys.try_get());
    ok = keys.try_get(2);
    `CHECK("discarded try_get", ok == 0)

    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule
`undef CHECK

// ==== sv_type_and_class_forms ====
// IEEE 1800-2017 20.6.2: $bits of a data type; 7.4.1: a packed array of a
// named vector type; 23.2.2.3: a net port of a named type; 13.3: a classic
// task argument typed by a later declaration; 8.6: class property writes,
// compound updates and constructors in a class declared in a module;
// 21.2.1.3: %e/%f/%g precision and their six-digit default; 21.3.1:
// $fopen returns zero for a file it cannot open.
typedef logic [3:0] nibble_t;
typedef nibble_t [2:0] triple_t;

module sv_type_and_class_forms_child(input wire nibble_t n, output nibble_t m);
  assign m = ~n;
endmodule

module sv_type_and_class_forms;
  class counter;
    int count;
    function new();
      count = 2;
    endfunction
    task add(int amount);
      count += amount;
    endtask
  endclass

  typedef enum integer { IDLE, BUSY } state_t;
  int failures = 0;
  triple_t t;
  nibble_t [1:0] pair;
  nibble_t n = 4'h3, m;
  counter c;
  string text;

  sv_type_and_class_forms_child child(n, m);

  task check(input [63:0] got, input [63:0] expected, input string what);
    if (got !== expected) begin
      $display("FAIL %s: got %h expected %h", what, got, expected);
      failures++;
    end
  endtask

  task classic;
    input state;
    state_t state;
    check($bits(state), 32, "classic argument data type");
    check(state, BUSY, "classic argument value");
  endtask

  initial begin
    integer fd;
    check($bits(int), 32, "$bits(int)");
    check($bits(integer), 32, "$bits(integer)");
    check($bits(byte), 8, "$bits(byte)");
    check($bits(logic [7:0]), 8, "$bits(logic [7:0])");
    check($bits(nibble_t), 4, "$bits(typedef)");
    t = 12'habc;
    check($bits(t), 12, "named packed array width");
    check(t[0], 4'hc, "named packed array element");
    check($bits(t[1]), 4, "named packed array element width");
    pair = 8'h5a;
    check(pair[1], 4'h5, "named packed declaration");
    c = new;
    c.add(5);
    check(c.count, 7, "module class compound update");
    classic(BUSY);
    text = $sformatf("%.2f %8.3f %e %g %f", 3.14159, 2.5, 3.14159, 3.14159,
        1.5);
    if (text != "3.14    2.500 3.141590e+00 3.14159 1.500000") begin
      $display("FAIL formats: '%s'", text);
      failures++;
    end
    fd = $fopen("no_such_directory/no_such_file.txt", "r");
    check(fd, 0, "$fopen failure");
    #1;
    check(m, 4'hc, "net port of a named type");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_typed_packed_pattern_context_batch59 ====
typedef struct packed {
  logic [7:0] high;
  logic [7:0] low;
} packed_value_t;

module b59_typed_packed_pattern_context;
  packed_value_t value;

  initial begin
    value = '{8'h12, 8'h34};
    if (value !== 16'h1234)
      $fatal(1, "packed struct member order changed");
    if (value !== packed_value_t'{high: 8'h12, low: 8'h34})
      $fatal(1, "typed assignment pattern did not use its declared type");
    if (value === packed_value_t'{high: 8'h12, default: '0})
      $fatal(1, "typed default pattern comparison matched incorrectly");
    if (!(value == 16'h1234))
      $fatal(1, "ordinary packed equality control failed");
    $display("PASS");
  end
endmodule


// ==== sv_typed_packed_pattern_edges_batch59 ====
typedef union packed {
  logic [7:0] octet;
  logic [7:0] raw;
} choice_t;

typedef struct packed signed {
  logic [7:0] payload;
} signed_byte_t;

typedef struct packed {
  logic [7:0] payload;
} shadow_t;

module b59_typed_packed_pattern_edges;
  initial begin
    if (choice_t'{octet: 8'hA5} !== 8'hA5)
      $fatal(1, "typed packed-union member pattern failed");
    if (signed_byte_t'{payload: 8'h80} !== 16'shFF80)
      $fatal(1, "signed packed-structure pattern did not sign-extend");
    if (shadow_t'{payload: 8'h5A} !== 8'h5A)
      $fatal(1, "module-scope typed pattern control failed");
    begin : local_type_scope
      typedef struct packed {
        logic [3:0] payload;
      } shadow_t;
      if (shadow_t'{payload: 4'hD} !== 4'hD)
        $fatal(1, "local typedef did not shadow the module typedef");
    end
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_typedef_alias ====
// IEEE 1800-2023 6.18, 6.22.1 a: a typedef that renames a type is that
// type. An unpacked structure assigns to and from its aliases, through a
// chain of aliases, a block's alias and a package's; an enumeration's
// alias has the enumeration's methods and literals; a typeless mailbox
// (15.4.9) takes a message of an alias's type into the renamed type.
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
package sv_typedef_alias_pkg;
  typedef struct { int a; } shape_t;
  typedef enum logic [1:0] { P0 = 1, P1 = 2 } level_t;
endpackage

module sv_typedef_alias;
  typedef struct { int a; } s_t;
  typedef s_t s2_t;
  typedef s2_t s3_t;
  typedef enum { RED, GREEN, BLUE } color_t;
  typedef color_t hue_t;
  typedef sv_typedef_alias_pkg::shape_t shape2_t;
  typedef sv_typedef_alias_pkg::level_t level2_t;
  int failures;

  initial begin
    s_t base;
    s3_t chained;
    sv_typedef_alias_pkg::shape_t shape;
    shape2_t shape_alias;
    hue_t hue;
    color_t color;
    level2_t level;
    static mailbox box = new;
    int got;

    base.a = 5;
    chained = base;
    `CHECK("structure to alias chain", chained.a == 5)
    chained.a = 6;
    base = chained;
    `CHECK("alias chain to structure", base.a == 6)
    begin
      typedef s3_t s4_t;
      s4_t local_alias;
      local_alias = base;
      `CHECK("block alias", local_alias.a == 6)
    end
    shape_alias.a = 7;
    shape = shape_alias;
    `CHECK("package structure alias", shape.a == 7)

    hue = GREEN;
    `CHECK("enumeration alias name", hue.name() == "GREEN")
    `CHECK("enumeration alias next", hue.next() == BLUE)
    color = hue;
    `CHECK("enumeration alias to enumeration", color == GREEN)
    level = sv_typedef_alias_pkg::P1;
    `CHECK("package enumeration alias", level.name() == "P1"
      && level.first() == sv_typedef_alias_pkg::P0)

    box.put(hue);
    got = box.try_get(color);
    `CHECK("mailbox alias message", got > 0 && color == GREEN)
    box.put(color_t'(2));
    got = box.try_get(hue);
    `CHECK("mailbox message into alias", got > 0 && hue == BLUE)

    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule
`undef CHECK

// ==== sv_typedef_packed_over_type_parameter ====
// IEEE 1800-2023 7.4.1: packed arrays are made of only the single bit data
// types (bit, logic, reg), enumerated types, and other packed arrays and
// structures. A typedef that declares packed dimensions over a type
// parameter (in a class, selected as V::arr_t, or in a module) is legal for
// such actuals; elaboration rejects `shortint` or `int` actuals with
// FSIM-ELAB-SVTYPEPARAM-005 (tests/app/workspace_application_test.cpp).
// Expected values are from the LRM; not yet verified on a commercial
// simulator.
typedef enum logic [1:0] { E0, E1, E2 } pair_t_c1;

class packed_owner #(type U = bit);
  typedef U [2:0] arr_t;
endclass

module class_user #(type V = packed_owner#(bit));
  V::arr_t a;
endmodule

module typedef_user #(type U = bit);
  typedef U [1:0] t;
  t x;
endmodule

module sv_typedef_packed_over_type_parameter;
  class_user defaulted();
  class_user #(packed_owner#(logic)) four_state();
  typedef_user #(logic) bits();
  typedef_user #(pair_t_c1) pairs();

  initial begin
    #1;
    if ($bits(defaulted.a) != 3)
      $fatal(1, "packed_owner#(bit)::arr_t: %0d", $bits(defaulted.a));
    if ($bits(four_state.a) != 3)
      $fatal(1, "packed_owner#(logic)::arr_t: %0d", $bits(four_state.a));
    four_state.a = 3'bx01;
    #1;
    if (four_state.a[0] !== 1'b1 || four_state.a[2] !== 1'bx)
      $fatal(1, "packed_owner#(logic)::arr_t is four-state: %b",
        four_state.a);
    if ($bits(bits.x) != 2)
      $fatal(1, "typedef logic [1:0]: %0d", $bits(bits.x));
    if ($bits(pairs.x) != 4)
      $fatal(1, "typedef pair_t [1:0]: %0d", $bits(pairs.x));
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_typedef_real_declarations ====
// IEEE 1800-2023 6.18, 6.12: a declaration whose type is a typedef of real,
// shortreal or realtime is a real object: variables, ports, function
// results and arguments, class properties, type parameters, casts and
// arithmetic all follow the typedef. Class property initializers follow
// the declared type too (8.5), including plain real properties and
// literals.
typedef real r_t;
typedef shortreal s_t_c4;
typedef realtime rt_t;
typedef r_t rr_t;

class box_c2;
  r_t x = 1.5;
  function new(r_t a);
    x = a;
  endfunction
  function r_t twice();
    return x * 2.0;
  endfunction
endclass

class start;
  real a = 1.5;
  real d = 3;
  shortreal s = 0.75;
  realtime t = 2.5;
  r_t z = 1.25;
  int u = 1_000;
  static r_t shared = 0.5;
  function r_t get_z();
    return z;
  endfunction
endclass

module child_c3(input r_t p, output r_t q);
  always_comb q = p * 2.0;
endmodule

module generic_leaf #(parameter type T = real);
  T x;
  initial begin
    x = 2.5;
    if (x * 2.0 != 5.0) $fatal(1, "type parameter real arithmetic");
    if ($realtobits(x) != 64'h4004000000000000)
      $fatal(1, "type parameter real bits");
  end
endmodule

module sv_typedef_real_declarations;
  r_t v;
  s_t_c4 sv;
  rt_t tv;
  rr_t cv;
  r_t pin = 1.25;
  r_t qout;
  real viewed;
  box_c2 b;

  function automatic r_t half(r_t a);
    return a / 2;
  endfunction
  function automatic r_t from_int(int i);
    return i;
  endfunction

  child_c3 u(.p(pin), .q(qout));
  generic_leaf #(.T(r_t)) gl();
  generic_leaf #(.T(rr_t)) glc();

  localparam r_t RP = 2.5;
  start st;

  initial begin
    if (RP != 2.5 || $realtobits(RP) != 64'h4004000000000000)
      $fatal(1, "typedef real local parameter");
    st = new;
    if (st.a != 1.5) $fatal(1, "real property literal initializer");
    if (st.d != 3.0) $fatal(1, "integer literal into real property");
    if (st.s != 0.75) $fatal(1, "shortreal property initializer");
    if (st.t != 2.5) $fatal(1, "realtime property initializer");
    if (st.z != 1.25 || st.get_z() / 5 != 0.25)
      $fatal(1, "typedef real property initializer");
    if (st.u != 1000) $fatal(1, "underscored literal initializer");
    if (start::shared * 4 != 2.0) $fatal(1, "static typedef real property");
    v = 2.5;
    if (v * 2.0 != 5.0) $fatal(1, "variable arithmetic");
    if (v / 2 != 1.25) $fatal(1, "variable real division");
    if ($realtobits(v * 2.0) != 64'h4014000000000000)
      $fatal(1, "realtobits of product");
    if ($realtobits(v) != 64'h4004000000000000) $fatal(1, "realtobits");
    v = 3;
    if (v / 2 != 1.5) $fatal(1, "integer assigned to real typedef");
    sv = 1.5;
    if (sv * 2.0 != 3.0) $fatal(1, "shortreal typedef arithmetic");
    if ($shortrealtobits(sv) != 32'h3fc00000) $fatal(1, "shortrealtobits");
    tv = 2.5;
    if ($realtobits(tv) != 64'h4004000000000000) $fatal(1, "realtime bits");
    cv = 2.5;
    if (cv / 2 != 1.25) $fatal(1, "chained typedef");
    if (half(5) != 2.5) $fatal(1, "argument and result conversion");
    if (from_int(3) / 2.0 != 1.5) $fatal(1, "result conversion");
    if (r_t'(7) / 2 != 3.5) $fatal(1, "cast to typedef real");
    viewed = half(2.5);
    if (viewed != 1.25) $fatal(1, "result stored in real");
    b = new(2.5);
    if (b.twice() != 5.0) $fatal(1, "class property");
    if (b.x / 2 != 1.25) $fatal(1, "class property division");
    #1;
    if (qout != 2.5) $fatal(1, "port arithmetic");
    $display("PASS");
  end
endmodule


// ==== sv_typedef_string_declarations ====
// IEEE 1800-2023 6.16, 6.18, 6.24.1: a declaration whose type is a typedef of
// string, directly or through another typedef, is a string: variables,
// parameters, local parameters, function results and arguments, class
// properties and casts all follow the typedef.
typedef string str_t;
typedef str_t str2_t;

class holder_c6;
  str_t name = "cls";
  function new(str_t n);
    name = n;
  endfunction
  function str_t shout();
    return {name, "!"};
  endfunction
endclass

module child_c5 #(parameter str_t P = "param", parameter str2_t EXPECT = P);
  initial begin
    if (P != EXPECT) $fatal(1, "string typedef parameter");
  end
endmodule

module sv_typedef_string_declarations;
  str_t v;
  str2_t w;
  string plain;
  localparam str_t LP = "local";
  localparam str2_t LQ = "chain";
  holder_c6 h;

  function automatic str_t join_text(str_t a, str2_t b);
    return {a, "-", b};
  endfunction
  function automatic str2_t twice(str_t a);
    return {a, a};
  endfunction

  child_c5 c_default();
  child_c5 #(.P("over"), .EXPECT("over")) c_override();

  initial begin
    v = "abc";
    w = v;
    plain = w;
    if (plain != "abc") $fatal(1, "assignment between typedef strings");
    plain = "xyz";
    v = str_t'(plain);
    if (v != "xyz") $fatal(1, "cast to typedef string");
    w = str2_t'(16'h4849);
    if (w != "HI") $fatal(1, "cast of a packed value to a chained typedef");
    plain = join_text(v, "q");
    if (plain != "xyz-q") $fatal(1, "argument and result");
    w = twice("ab");
    if (w != "abab") $fatal(1, "chained typedef result");
    if (LP != "local") $fatal(1, "typedef string localparam");
    if (LQ != "chain") $fatal(1, "chained typedef localparam");
    h = new("obj");
    if (h.shout() != "obj!") $fatal(1, "class property and result");
    $display("PASS");
  end
endmodule


// ==== sv_typeless_mailbox ====
// IEEE 1800-2023 15.4: a mailbox declared without a parameter is typeless
// (15.4.9) and carries messages of any type. get, peek, try_get and
// try_peek take the oldest message when its type is equivalent to the
// type of their variable (6.22.2): packed integral types of the same width,
// signedness and state count, real and realtime, the same enumeration or
// class. try_get and try_peek return a negative integer and leave the
// message when the types differ (15.4.6, 15.4.8). A waiting get receives
// a later put. A typed pattern's message has the type its name selects,
// a typedef of the module, an imported one or a package-qualified one
// (10.9). An enumeration literal and a cast to an enumeration have the
// enumeration's type (6.19.3, 6.24.1), which no other package's
// enumeration of the same name shares; two specializations of one
// parameterized class are different types, two handles of one are the
// same (8.25, 6.22.1). A function call's message has the function's return
// type (13.4.1) and a method call's the type its class declares (8.10); a
// built-in method's has the type its clause gives: string methods (6.16),
// an enumeration's first/next of the enumeration and num of int (6.19.5),
// an array's size of int (7.5.1); a system function's has the type its
// clause gives: $urandom and $urandom_range int unsigned (18.13), $random
// integer (20.14.1), $time time and $realtime realtime (20.3), $sformatf
// and $typename string (21.3.3, 20.6.1), $cast int (6.24.2), $bits and the
// array queries integer (20.6.2, 20.7), $clog2 and $rtoi integer (20.8.1,
// 20.5), $stime logic [31:0] (20.3.2), $realtobits bit [63:0] and
// $shortrealtobits bit [31:0] (20.5), $countones and $countbits int and
// $onehot and $isunknown bit (20.9), $itor, $bitstoreal and $sqrt real
// (20.5, 20.8.2), the file and plusarg functions integer (21.3, 21.6);
// $signed and $unsigned have their operand's type with the sign changed
// (11.7) and $sampled its operand's (16.9.3).
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
package sv_typeless_mailbox_pkg;
  typedef struct packed { logic [3:0] hi; logic [3:0] lo; } shared_t;
endpackage

package sv_typeless_mailbox_other;
  typedef enum { P_RED, P_GREEN } color_t;
endpackage

module sv_typeless_mailbox;
  import sv_typeless_mailbox_pkg::*;
  typedef enum { RED, GREEN, BLUE } color_t;
  typedef struct packed { logic [3:0] hi; logic [3:0] lo; } pair_t;
  class packet;
    int id;
    function new(int id);
      this.id = id;
    endfunction
  endclass
  class sized #(int W = 1);
    bit [W-1:0] value;
  endclass

  class maker;
    function packet make(int id);
      make = new(id);
    endfunction
    function color_t pick();
      return GREEN;
    endfunction
    function shortint narrow();
      return 3;
    endfunction
  endclass
  function int plain();
    return 4;
  endfunction
  function color_t chosen();
    return BLUE;
  endfunction
  function real half();
    return 2.5;
  endfunction

  mailbox box = new;
  mailbox bounded = new(1);
  int failures;

  initial begin
    int i;
    bit signed [31:0] same_as_int;
    byte b;
    logic [7:0] l8;
    reg [7:0] r8;
    string s;
    real r;
    realtime rt;
    color_t c;
    pair_t p;
    packet pk;
    int status;

    // A string literal is integral (11.10) and a sized literal is 4-state,
    // so the string and byte messages are put from variables.
    s = "text";
    b = 8'shA5;
    box.put(42);
    box.put(s);
    s = "";
    box.put(b);
    b = 0;
    box.put(3.5);
    box.put(BLUE);
    box.put(pair_t'{4'h1, 4'h2});
    pk = new(7);
    box.put(pk);
    `CHECK("num after puts", box.num() == 7)

    // The oldest message is an int; a string variable does not take it.
    status = box.try_get(s);
    `CHECK("try_get string of int is negative", status < 0)
    status = box.try_peek(b);
    `CHECK("try_peek byte of int is negative", status < 0)
    `CHECK("mismatch leaves the message", box.num() == 7)
    // bit signed [31:0] is equivalent to int.
    status = box.try_peek(same_as_int);
    `CHECK("try_peek equivalent type", status > 0 && same_as_int == 42)
    box.get(i);
    `CHECK("get int", i == 42)
    box.get(s);
    `CHECK("get string", s == "text")
    status = box.try_get(l8);
    `CHECK("try_get unsigned of signed byte message is negative", status < 0)
    box.get(b);
    `CHECK("get byte", b == 8'shA5)
    box.get(rt);
    `CHECK("get realtime of real message", rt == 3.5)
    status = box.try_get(i);
    `CHECK("try_get int of enum is negative", status < 0)
    box.peek(c);
    `CHECK("peek enum", c == BLUE)
    box.get(c);
    box.get(p);
    `CHECK("get packed struct", p.hi == 4'h1 && p.lo == 4'h2)
    pk = null;
    box.get(pk);
    `CHECK("get class handle", pk != null && pk.id == 7)
    `CHECK("empty", box.num() == 0)
    status = box.try_get(i);
    `CHECK("try_get empty is zero", status == 0)

    // logic [7:0] and reg [7:0] are the same type.
    bounded.put(8'hC3);
    status = bounded.try_put(8'h00);
    `CHECK("bounded mailbox full", status == 0)
    bounded.get(r8);
    `CHECK("get reg of logic message", r8 == 8'hC3)

    // A waiting get takes a later put.
    fork
      begin
        box.get(r);
      end
      begin
        #5 box.put(2.25);
      end
    join
    `CHECK("waiting get", r == 2.25 && $time == 5)

    // Patterns typed by a package's typedef, imported and qualified.
    begin
      shared_t shared;
      box.put(shared_t'{4'h5, 4'h6});
      box.get(shared);
      `CHECK("imported typed pattern message", shared == 8'h56)
      box.put(sv_typeless_mailbox_pkg::shared_t'{4'h7, 4'h8});
      box.get(shared);
      `CHECK("qualified typed pattern message", shared == 8'h78)
    end

    // Enumeration literals and casts carry their enumeration.
    begin
      color_t color;
      sv_typeless_mailbox_other::color_t other;
      int got;
      box.put(GREEN);
      got = box.try_get(other);
      `CHECK("literal not another package's enumeration", got < 0)
      got = box.try_get(color);
      `CHECK("literal of the enumeration", got > 0 && color == GREEN)
      box.put(color_t'(2));
      got = box.try_get(color);
      `CHECK("cast to the enumeration", got > 0 && color == BLUE)
      box.put(sv_typeless_mailbox_other::P_GREEN);
      got = box.try_get(color);
      `CHECK("package literal not the module's enumeration", got < 0)
      got = box.try_get(other);
      `CHECK("package literal of its enumeration",
        got > 0 && other == sv_typeless_mailbox_other::P_GREEN)
    end

    // Specializations of one parameterized class.
    begin
      static sized #(4) four = new;
      sized #(4) four_again;
      sized #(8) eight;
      int got;
      four.value = 4'hA;
      box.put(four);
      got = box.try_get(eight);
      `CHECK("other specialization", got < 0)
      got = box.try_get(four_again);
      `CHECK("same specialization", got > 0 && four_again.value == 4'hA)
    end

    // Call and method results.
    begin
      static maker mk = new;
      color_t color;
      packet handle;
      shortint narrow;
      string text;
      byte code;
      integer number;
      real value;
      int got;
      int whole;
      int sizes[3];
      box.put(plain());
      got = box.try_peek(color);
      `CHECK("function int not an enumeration", got < 0)
      got = box.try_get(whole);
      `CHECK("function int", got > 0 && whole == 4)
      box.put(chosen());
      got = box.try_peek(whole);
      `CHECK("function enumeration not int", got < 0)
      got = box.try_get(color);
      `CHECK("function enumeration", got > 0 && color == BLUE)
      box.put(half());
      got = box.try_get(value);
      `CHECK("function real", got > 0 && value == 2.5)
      box.put(mk.make(9));
      got = box.try_get(handle);
      `CHECK("method class handle", got > 0 && handle.id == 9)
      box.put(mk.pick());
      got = box.try_get(color);
      `CHECK("method enumeration", got > 0 && color == GREEN)
      box.put(mk.narrow());
      got = box.try_peek(whole);
      `CHECK("method shortint not int", got < 0)
      got = box.try_get(narrow);
      `CHECK("method shortint", got > 0 && narrow == 3)
      text = "abc";
      box.put(text.len());
      got = box.try_peek(narrow);
      `CHECK("len not shortint", got < 0)
      got = box.try_get(whole);
      `CHECK("len int", got > 0 && whole == 3)
      box.put(text.substr(1, 2));
      got = box.try_get(text);
      `CHECK("substr string", got > 0 && text == "bc")
      box.put(text.getc(0));
      got = box.try_get(code);
      `CHECK("getc byte", got > 0 && code == "b")
      text = "12";
      box.put(text.atoi());
      got = box.try_peek(whole);
      `CHECK("atoi not int", got < 0)
      got = box.try_get(number);
      `CHECK("atoi integer", got > 0 && number == 12)
      color = RED;
      box.put(color.next());
      got = box.try_get(color);
      `CHECK("enumeration next", got > 0 && color == GREEN)
      box.put(color.num());
      got = box.try_get(whole);
      `CHECK("enumeration num", got > 0 && whole == 3)
      box.put(sizes.size());
      got = box.try_get(whole);
      `CHECK("array size", got > 0 && whole == 3)
      `CHECK("results all taken", box.num() == 0)
      begin
        int unsigned draw;
        time now;
        box.put($urandom);
        got = box.try_peek(whole);
        `CHECK("urandom not int", got < 0)
        got = box.try_get(draw);
        `CHECK("urandom int unsigned", got > 0)
        box.put($urandom_range(3, 1));
        got = box.try_get(draw);
        `CHECK("urandom_range int unsigned",
               got > 0 && draw >= 1 && draw <= 3)
        box.put($random);
        got = box.try_peek(whole);
        `CHECK("random not int", got < 0)
        got = box.try_get(number);
        `CHECK("random integer", got > 0)
        box.put($time);
        got = box.try_peek(number);
        `CHECK("time not integer", got < 0)
        got = box.try_get(now);
        `CHECK("time", got > 0 && now == $time)
        box.put($realtime);
        got = box.try_get(value);
        `CHECK("realtime", got > 0 && value == $realtime)
        box.put($sformatf("%0d", 7));
        got = box.try_get(text);
        `CHECK("sformatf string", got > 0 && text == "7")
        box.put($typename(whole));
        got = box.try_get(text);
        `CHECK("typename string", got > 0 && text == "int")
        box.put($cast(color, 1));
        got = box.try_get(whole);
        `CHECK("cast int", got > 0 && whole == 1 && color == GREEN)
        `CHECK("system results all taken", box.num() == 0)
      end
      begin
        integer four;
        bit one;
        logic [7:0] bits8;
        logic signed [7:0] sbits8;
        static logic [7:0] probe = 8'h35;
        static logic signed [7:0] negative = -8'sd3;
        integer fd;
        integer unsigned stamp;
        int unsigned two_state;
        bit [63:0] bits64;
        logic [63:0] logic64;
        box.put($bits(probe));
        got = box.try_peek(whole);
        `CHECK("bits not int", got < 0)
        got = box.try_get(four);
        `CHECK("bits integer", got > 0 && four == 8)
        box.put($countones(probe));
        got = box.try_peek(four);
        `CHECK("countones not integer", got < 0)
        got = box.try_get(whole);
        `CHECK("countones int", got > 0 && whole == 4)
        box.put($countbits(probe, '0));
        got = box.try_get(whole);
        `CHECK("countbits int", got > 0 && whole == 4)
        box.put($onehot(probe));
        got = box.try_get(one);
        `CHECK("onehot bit", got > 0 && one == 1'b0)
        box.put($isunknown(probe));
        got = box.try_get(one);
        `CHECK("isunknown bit", got > 0 && one == 1'b0)
        box.put($itor(5));
        got = box.try_get(value);
        `CHECK("itor real", got > 0 && value == 5.0)
        box.put($bitstoreal(64'h4004000000000000));
        got = box.try_get(value);
        `CHECK("bitstoreal real", got > 0 && value == 2.5)
        box.put($sqrt(16.0));
        got = box.try_get(value);
        `CHECK("sqrt real", got > 0 && value == 4.0)
        box.put($signed(probe));
        got = box.try_peek(bits8);
        `CHECK("signed not unsigned", got < 0)
        got = box.try_get(sbits8);
        `CHECK("signed of the operand", got > 0 && sbits8 == 8'sh35)
        box.put($unsigned(negative));
        got = box.try_peek(sbits8);
        `CHECK("unsigned not signed", got < 0)
        got = box.try_get(bits8);
        `CHECK("unsigned of the operand", got > 0 && bits8 == 8'hfd)
        box.put($sampled(probe));
        got = box.try_get(bits8);
        `CHECK("sampled of the operand", got > 0 && bits8 == 8'h35)
        box.put($left(probe));
        got = box.try_peek(whole);
        `CHECK("left not int", got < 0)
        got = box.try_get(four);
        `CHECK("left integer", got > 0 && four == 7)
        box.put($dimensions(probe));
        got = box.try_get(four);
        `CHECK("dimensions integer", got > 0 && four == 1)
        box.put($size(probe));
        got = box.try_get(four);
        `CHECK("size integer", got > 0 && four == 8)
        box.put($test$plusargs("sv_typeless_mailbox_absent"));
        got = box.try_peek(whole);
        `CHECK("test plusargs not int", got < 0)
        got = box.try_get(four);
        `CHECK("test plusargs integer", got > 0 && four == 0)
        fd = $fopen("sv_typeless_mailbox.txt", "w");
        box.put($fopen("sv_typeless_mailbox_more.txt", "w"));
        got = box.try_get(four);
        `CHECK("fopen integer", got > 0 && four != 0)
        $fclose(four);
        box.put($feof(fd));
        got = box.try_get(four);
        `CHECK("feof integer", got > 0)
        box.put($fgetc(fd));
        got = box.try_get(four);
        `CHECK("fgetc integer", got > 0)
        $fclose(fd);
        box.put($clog2(9));
        got = box.try_peek(whole);
        `CHECK("clog2 not int", got < 0)
        got = box.try_get(four);
        `CHECK("clog2 integer", got > 0 && four == 4)
        box.put($rtoi(-2.5));
        got = box.try_peek(whole);
        `CHECK("rtoi not int", got < 0)
        got = box.try_get(four);
        `CHECK("rtoi integer", got > 0 && four == -2)
        box.put($stime);
        got = box.try_peek(two_state);
        `CHECK("stime not int unsigned", got < 0)
        got = box.try_peek(four);
        `CHECK("stime not integer", got < 0)
        got = box.try_get(stamp);
        `CHECK("stime logic 32", got > 0 && stamp == $stime)
        box.put($realtobits(2.5));
        got = box.try_peek(logic64);
        `CHECK("realtobits not logic", got < 0)
        got = box.try_get(bits64);
        `CHECK("realtobits bit 64", got > 0 && bits64 == 64'h4004000000000000)
        `CHECK("more system results all taken", box.num() == 0)
      end
    end

    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule
`undef CHECK

// ==== sv_typename_type_parameter ====
// IEEE 1800-2023 20.6.1: $typename of a typedef name, or of a type parameter
// bound to one, names the type the typedef declares with its scope: a
// structure of the instantiating module, a package enumeration or packed
// structure, a typedef renaming a structure, and built-in types.
`define CHECK(what, got, want) \
  if ((got) != (want)) begin \
    $display("FAIL %s: %s", what, got); \
    failures++; \
  end
package sv_typename_type_parameter_pkg;
  typedef enum { A, B } e_t;
  typedef struct packed { bit x; } ps_t;
endpackage

module sv_typename_type_parameter_child #(type T = int, type U = int,
    type V = int) (output string names);
  initial names = {$typename(T), "|", $typename(U), "|", $typename(V)};
endmodule

module sv_typename_type_parameter;
  typedef struct { int a; } s_t;
  typedef s_t s2_t;
  typedef int int_t;
  typedef logic [3:0] nib_t;
  string first;
  string second;
  int failures;

  sv_typename_type_parameter_child #(.T(s_t),
      .U(sv_typename_type_parameter_pkg::e_t), .V(s2_t)) u(first);
  sv_typename_type_parameter_child #(.T(int_t), .U(nib_t),
      .V(sv_typename_type_parameter_pkg::ps_t)) v(second);

  initial begin
    #1;
    `CHECK("structure typedef", $typename(s_t),
      "struct{int a;}sv_typename_type_parameter.s_t")
    `CHECK("renamed structure", $typename(s2_t),
      "struct{int a;}sv_typename_type_parameter.s_t")
    `CHECK("package enumeration",
      $typename(sv_typename_type_parameter_pkg::e_t),
      "enum{A=32'sd0,B=32'sd1}sv_typename_type_parameter_pkg::e_t")
    `CHECK("integer typedef", $typename(int_t), "int")
    `CHECK("type parameters", first,
      {"struct{int a;}sv_typename_type_parameter.s_t|",
       "enum{A=32'sd0,B=32'sd1}sv_typename_type_parameter_pkg::e_t|",
       "struct{int a;}sv_typename_type_parameter.s_t"})
    `CHECK("built-in type parameters", second,
      {"int|logic[3:0]|struct packed{bit x;}",
       "sv_typename_type_parameter_pkg::ps_t"})
    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule
`undef CHECK


// ==== sv_array_size_names ====
// `[name]` is an array size when the name is a constant and an index type
// when it is a type (IEEE 1800-2023 7.4.2, 7.8), whichever scope declares it
// (23.9, 26.3).
package sv_array_size_names_pkg;
  localparam int P3 = 3;
  localparam int L = 7;
  typedef byte key_t;
  typedef enum { A0, A1, A2, E3 } e_t;
  typedef logic [6:2] sized_t [P3];
  class Base;
    localparam int N = 3;
    typedef byte t;
  endclass
endpackage
module sv_array_size_names;
  import sv_array_size_names_pkg::*;
  localparam int L = 2;
  logic [6:2] wild [P3];
  int scoped [sv_array_size_names_pkg::P3];
  int literal [E3];
  int by_type [key_t];
  int by_scoped_type [sv_array_size_names_pkg::key_t];
  sized_t by_typedef;
  wire nets [P3];
  int two [L][P3 + 1];
  int second_type [2][sv_array_size_names_pkg::key_t];
  class Derived extends Base;
    int sized [N];
    int keyed [t];
  endclass
  Derived derived = new;
  // A method written outside its class reads the class's names, inherited
  // ones too (8.24, 23.9).
  class Outside extends Base;
    localparam int OWN = 4;
    typedef enum { O0, O1, COUNT } o_t;
    extern function int by_own(int a [OWN]);
    extern function int by_inherited();
    extern task by_literal(output int size);
  endclass
  function int Outside::by_own(int a [OWN]);
    int v [OWN];
    return $size(v) + $size(a) + a[1];
  endfunction
  function int Outside::by_inherited();
    int v [N];
    return $size(v);
  endfunction
  task Outside::by_literal(output int size);
    int v [COUNT];
    size = $size(v);
  endtask
  Outside outside = new;
  int four [4] = '{10, 20, 30, 40};
  int by_literal;
  // Constants of a block whose types are typedefs of an unpacked array, a
  // string and a structure with a string member (6.20.2, 7.2, 7.4.2).
  typedef int three_t [3];
  typedef string text_t;
  typedef struct { int number; string text; } mixed_t;
  typedef byte small_t;
  typedef small_t smalls_t [2];
  typedef text_t texts_t [2];
  int in_array, in_text, in_number, in_mixed;
  int from_element, sized_by_element, in_small, in_texts;
  // The bits of a vector of a named type have the numbers of its range, also
  // in an element of an array (IEEE 1800-2017 6.18, 7.4.1).
  typedef logic [0:4] ascending_t;
  function automatic int ascending_read(int value);
    ascending_t whole, list[3];
    whole = value; list[1] = value;
    return {whole[4], whole[0], list[1][4], list[1][0]};
  endfunction
  function automatic int ascending_write(int value);
    ascending_t whole;
    whole = 0; whole[4] = value;
    return whole;
  endfunction
  localparam int ASCENDING_READ = ascending_read(1);
  localparam int ASCENDING_WRITE = ascending_write(1);
  initial begin : typed
    localparam three_t A = '{5, 6, 7};
    localparam text_t T = "hey";
    localparam mixed_t M = '{8, "four"};
    localparam int E = A[2];
    localparam smalls_t B = '{-1, 'h34};
    localparam texts_t W = '{"ab", "c"};
    int sized [A[0]];
    in_array = A[1];
    from_element = E;
    sized_by_element = $size(sized);
    in_small = B[1][5:4];
    in_texts = W[0].len();
    in_text = T.len();
    in_number = M.number;
    in_mixed = M.text.len();
  end
  // A block's constant hides one around it from its own place on (6.21,
  // 23.9).
  localparam int HIDDEN = 9;
  int before_hiding, after_hiding, by_own_name, size_before, width_before;
  initial begin : hiding
    int sized [HIDDEN];
    bit [HIDDEN-1:0] bits;
    localparam int BEFORE = HIDDEN;
    localparam int HIDDEN = 2;
    localparam int AFTER = HIDDEN;
    before_hiding = BEFORE;
    size_before = $size(sized);
    width_before = $bits(bits);
    after_hiding = AFTER;
  end
  // Elements whose type is a typedef's name, two-dimensional arrays and the
  // members of an element, in constants, sizes and functions (6.18, 7.2.1).
  typedef struct packed { bit [3:0] high, low; } pair_t;
  int named_element, named_size, element_member, two_dimensions, packed_member;
  initial begin : named_elements
    localparam small_t B [2] = '{8'h12, 8'h34};
    localparam pair_t S [2] = '{'{2, 3}, '{4, 5}};
    localparam pair_t [1:0] Q = '{'{2, 3}, '{4, 5}};
    localparam small_t D [2][2] = '{'{1, 2}, '{3, 4}};
    localparam int E = B[1];
    localparam int M = S[1].low;
    localparam int P = Q[1].low;
    localparam int T = D[1][0];
    int sized [B[0]];
    named_element = E;
    named_size = $size(sized);
    element_member = M;
    packed_member = P;
    two_dimensions = T;
  end
  function automatic int member_in_function(int index);
    pair_t v [2];
    v[1] = '{4, 5};
    return v[index].low;
  endfunction
  localparam int FUNCTION_MEMBER = member_in_function(1);
  // Before a method declares it, a name is the one its class inherits
  // (8.13, 23.9).
  class Hides extends Base;
    function int before_own();
      int v [N];
      localparam int N = 2;
      return $size(v) * 10 + N;
    endfunction
  endclass
  Hides hides = new;
  localparam int N = 5;
  // The outer one may be a parameter an instance can override.
  parameter int OVERRIDABLE = 8;
  int parameter_width, parameter_left, parameter_size;
  initial begin : hiding_parameter
    logic [OVERRIDABLE-1:0] bits;
    int sized [OVERRIDABLE];
    localparam int OVERRIDABLE = 4;
    parameter_width = $bits(bits);
    parameter_left = $left(bits);
    parameter_size = $size(sized) + OVERRIDABLE;
  end
  initial begin : own_name
    localparam int HIDDEN = HIDDEN + 1;
    by_own_name = HIDDEN;
  end
  function automatic int constant_in_function();
    localparam int K = 3;
    int v [K];
    return $size(v);
  endfunction
  function automatic int type_in_function();
    typedef byte K;
    int v [K];
    v[7] = 1;
    v[9] = 1;
    return v.num();
  endfunction
  // A constant of a named or nested block (6.20.1), read there and by a
  // hierarchical name (23.6).
  int in_named, in_nested, packed_bits;
  initial begin : named
    localparam int B = 3;
    localparam struct packed { logic signed [3:0] low; byte high; } S = '{-3, 5};
    int v [B];
    bit [B:0] bits;
    in_named = $size(v);
    packed_bits = $bits(bits);
    begin : inner
      parameter int C = B + 2;
      int w [C];
      in_nested = $size(w);
    end
  end
  function automatic int adds(int x);
    localparam int F = 7;
    return x + F;
  endfunction
  int from_loop;
  for (genvar i = 4; i < 5; i++) begin : loop
    int v [i];
    initial from_loop = $size(v);
  end
  // What an element of a constant array of a named type is (6.12, 6.18,
  // 7.2.1, 7.4.1): a real, a value with x and z, a member with its own range.
  typedef real real_t;
  typedef logic [3:0] nibble_t;
  typedef nibble_t nibbles_t [2];
  typedef struct packed { logic [4:3] a; logic [7:4] b; } ranged_t;
  int real_product, unknown_kept, member_bit, member_part;
  initial begin : element_types
    localparam real_t R [2] = '{1.5, 2.25};
    localparam int PRODUCT = R[1] * 4;
    localparam nibbles_t X = '{4'b1x0z, 4'b0101};
    localparam nibble_t FIRST = X[0];
    localparam ranged_t S [2] = '{'{1, 10}, '{0, 5}};
    localparam logic BIT = S[0].a[3];
    localparam logic [1:0] PART = S[0].b[7:6];
    real_product = PRODUCT;
    unknown_kept = FIRST === 4'b1x0z;
    member_bit = BIT;
    member_part = PART;
  end
  // An x of an element is 0 in a two-state constant (6.3.1), also in a
  // generate condition and a size.
  localparam logic [3:0] UNKNOWN [2][2] = '{'{4'bxxx1, 5}, '{6, 7}};
  localparam int TWO_STATE = UNKNOWN[0][0];
  int two_state_size;
  if (TWO_STATE == 1) begin : two_state
    int list [TWO_STATE + 1];
    initial two_state_size = $size(list);
  end
  // A class's own name, then an inherited one, then one around the class
  // (8.13, 23.9), before a method declares a local of that name.
  class OwnOverInherited extends Base;
    typedef enum { N = 46 } own_t;
    function int size();
      int v [N];
      int N = 2;
      return $size(v) * 10 + N;
    endfunction
  endclass
  class OuterOverImported extends Base;
    function int size();
      int v [L];
      localparam int L = 3;
      return $size(v) * 10 + L;
    endfunction
  endclass
  class SizedBase #(int t = 1) extends Base;
  endclass
  class ByBaseParameter extends SizedBase #(24);
    function int size();
      int v [t];
      return $size(v);
    endfunction
  endclass
  OwnOverInherited own_over_inherited = new;
  OuterOverImported outer_over_imported = new;
  ByBaseParameter by_base_parameter = new;
  int failures;
  task automatic check(input string what, input int got, input int want);
    if (got != want) begin
      failures++;
      $display("FAIL %s: %0d, not %0d", what, got, want);
    end
  endtask
  initial begin
    typedef byte L;
    int hides_constant [L];
    #1;
    hides_constant[7] = 1;
    by_type[7] = 1;
    by_scoped_type[9] = 1;
    second_type[1][5] = 1;
    derived.keyed[1] = 1;
    check("a size by a wildcard import", $size(wild), 3);
    check("a size by a package scope", $size(scoped), 3);
    check("a size by an imported literal", $size(literal), 3);
    check("an index by an imported type", by_type.num(), 1);
    check("an index by a scoped type", by_scoped_type.num(), 1);
    check("a size in an imported typedef", $size(by_typedef), 3);
    check("a size of a net array", $size(nets), 3);
    check("two sizes, the first", $size(two), 2);
    check("two sizes, the second", $size(two, 2), 4);
    check("a scoped index in the second dimension", second_type[1].num(), 1);
    check("an inherited constant", $size(derived.sized), 3);
    check("an inherited type", derived.keyed.num(), 1);
    check("a function's constant", constant_in_function(), 3);
    check("another function's type of that name", type_in_function(), 2);
    check("a genvar", from_loop, 4);
    check("a block's type over a module's constant", hides_constant.num(), 1);
    check("a named block's constant", in_named, 3);
    check("a packed size by a named block's constant", packed_bits, 4);
    check("a nested block's parameter", in_nested, 5);
    check("a block's constant by a hierarchical name", named.B, 3);
    check("a nested block's parameter by a hierarchical name",
        sv_array_size_names.named.inner.C, 5);
    check("a function's constant by a hierarchical name", adds.F, 7);
    check("a signed member of a block's structure constant", named.S.low, -3);
    check("a method outside its class, by its own constant",
        outside.by_own(four), 28);
    check("a method outside its class, by an inherited constant",
        outside.by_inherited(), 3);
    outside.by_literal(by_literal);
    check("a method outside its class, by an enumeration literal",
        by_literal, 2);
    check("a block constant of an array typedef", in_array, 6);
    check("a block constant of a string typedef", in_text, 3);
    check("a block constant of a structure typedef", in_number, 8);
    check("its string member", in_mixed, 4);
    check("a constant before the block hides its name", before_hiding, 9);
    check("a constant after the block hides its name", after_hiding, 2);
    check("a size before the block hides its name", size_before, 9);
    check("a width before the block hides its name", width_before, 9);
    check("$bits of a width written before a constant hides its parameter",
          parameter_width, 8);
    check("$left of a width written before a constant hides its parameter",
          parameter_left, 7);
    check("a size written before a constant hides its parameter",
          parameter_size, 12);
    check("an element of a named type in a constant",
          named_element, 'h34);
    check("an element of a named type as a size", named_size, 'h12);
    check("a member of an array constant's element",
          element_member, 5);
    check("a member of a packed array constant's element",
          packed_member, 3);
    check("a real element of a named type", real_product, 9);
    check("x and z of an element of a named type", unknown_kept, 1);
    check("a bit of a member with its own range", member_bit, 1);
    check("a part of a member with its own range", member_part, 2);
    check("an element with x in a two-state constant", TWO_STATE + 1, 2);
    check("a two-state constant as a size", two_state_size, 2);
    check("a class's enumeration value over an inherited constant",
        own_over_inherited.size(), 462);
    check("a module's constant over an imported one",
        outer_over_imported.size(), 23);
    check("a base class's parameter over its own base's type",
        by_base_parameter.size(), 24);
    check("an element of a two-dimensional constant",
          two_dimensions, 3);
    check("a member of an element in a constant function",
          FUNCTION_MEMBER, 5);
    check("a bit of a named ascending vector in a constant function",
          ASCENDING_READ, 'b1010);
    check("a write of a bit of a named ascending vector in one",
          ASCENDING_WRITE, 1);
    check("an inherited size before a method hides its name",
          hides.before_own(), 32);
    check("a constant from an element of a constant", from_element, 7);
    check("a size from an element of a constant", sized_by_element, 5);
    check("an element of a named type", in_small, 3);
    check("an element of a named string type", in_texts, 2);
    check("a constant of its own name's outer value", by_own_name, 10);
    if (failures == 0) $display("PASS");
  end
endmodule
`resetall
