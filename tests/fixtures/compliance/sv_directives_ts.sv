// fsim: top=sv_uvm_port_connection_count_errors top=sv_uvm_port_size_implementations top=sv_uvm_super_statement_nonvirtual top=sv_buffer_gates_z_input top=sv_language_details_batch43 top=sv_language_details_batch44 top=sv_language_details_batch45 top=sv_language_details_batch46 top=sv_language_details_batch47 top=sv_language_details_batch49 top=sv_language_details_batch50 top=sv_language_details_batch51 top=sv_language_details_batch52 top=sv_language_details_batch53 top=sv_language_details_batch54
// SPDX-License-Identifier: Apache-2.0
// Topic file: 15 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== sv_uvm_port_connection_count_errors ====
// IEEE 1800.2-2020 5.5.2.1, 5.5.2.15, F.2.2.2, F.7.3.2: just before
// end_of_elaboration, each port, export and imp resolves its connections, its
// providers first, in the order of the component tree (children by name, each
// child's subtree before it); one whose count of implementations is below its
// minimum, or above a bounded maximum, reports a UVM_ERROR "Connection Error"
// from its port component, whose name is the port's full name. An error by
// then stops the run with the UVM_FATAL BUILDERR (the library's
// uvm_root::phase_started); its UVM_EXIT action calls die: no
// end_of_elaboration_phase or run_phase runs, the report summary prints,
// then $finish. Expected values from the LRM, the library and Vivado xsim
// 2025.2.1.
`include "uvm_macros.svh"
import uvm_pkg::*;

class sv_upcce_flags;
  static bit eoe_ran;
  static bit run_ran;
endclass

class sv_upcce_port extends uvm_port_base #(uvm_tlm_if_base #(int, int));
  function new(string name, uvm_component parent, int min_size,
               int max_size);
    super.new(name, parent, UVM_PORT, min_size, max_size);
  endfunction
  virtual function string get_type_name();
    return "sv_upcce_port";
  endfunction
endclass

class sv_upcce_sink extends uvm_component;
  uvm_analysis_imp #(int, sv_upcce_sink) imp;
  function new(string name, uvm_component parent);
    super.new(name, parent);
    imp = new("imp", this);
  endfunction
  function void write(int t);
  endfunction
endclass

class sv_upcce_env extends uvm_component;
  uvm_analysis_port #(int) lone;
  uvm_analysis_export #(int) dangling;
  uvm_analysis_export #(int) a_ok, b_ok;
  sv_upcce_port wide, narrow;
  sv_upcce_sink s1, s2;
  function new(string name, uvm_component parent);
    super.new(name, parent);
    lone = new("lone", this);
    dangling = new("dangling", this);
    a_ok = new("a_ok", this);
    b_ok = new("b_ok", this);
    wide = new("wide", this, 0, 1);
    narrow = new("narrow", this, 2, 3);
    s1 = new("s1", this);
    s2 = new("s2", this);
  endfunction
  function void connect_phase(uvm_phase phase);
    lone.connect(dangling);
    a_ok.connect(s1.imp);
    b_ok.connect(s2.imp);
    wide.connect(a_ok);
    wide.connect(b_ok);
    narrow.connect(a_ok);
  endfunction
endclass

class sv_upcce_test extends uvm_test;
  `uvm_component_utils(sv_upcce_test)
  sv_upcce_env e;
  function new(string name, uvm_component parent);
    super.new(name, parent);
  endfunction
  function void build_phase(uvm_phase phase);
    e = new("e", this);
  endfunction
  function void end_of_elaboration_phase(uvm_phase phase);
    sv_upcce_flags::eoe_ran = 1;
  endfunction
  task run_phase(uvm_phase phase);
    sv_upcce_flags::run_ran = 1;
  endtask
endclass

module sv_uvm_port_connection_count_errors;
  initial run_test("sv_upcce_test");
  final begin
    if (!sv_upcce_flags::eoe_ran && !sv_upcce_flags::run_ran)
      $display("PASS");
    else
      $display("FAIL eoe_ran=%0d run_ran=%0d", sv_upcce_flags::eoe_ran,
        sv_upcce_flags::run_ran);
  end
endmodule
`resetall

// ==== sv_uvm_port_size_implementations ====
// IEEE 1800.2-2020 5.5.2.12, 5.5.2.14, F.2.3: size() is the number of
// implementation ports a port reaches through its connections, resolved
// when end_of_elaboration starts: a port connected to a port connected to an
// imp, and a port connected to an export connected to an imp, each reach one
// imp; an imp is its own; an unconnected analysis port reaches none, and a
// port reaching the same imp twice counts it once. Writes reach each imp.
// Expected values from the LRM and Vivado xsim 2025.2.1.
`include "uvm_macros.svh"
import uvm_pkg::*;

class sv_upsi_sb extends uvm_component;
  uvm_analysis_imp #(int, sv_upsi_sb) imp;
  int total;
  function new(string name, uvm_component parent);
    super.new(name, parent);
    imp = new("imp", this);
  endfunction
  function void write(int t);
    total += t;
  endfunction
endclass

class sv_upsi_env extends uvm_component;
  uvm_analysis_port #(int) p1, p2, p3, both, lone;
  uvm_analysis_export #(int) e1;
  sv_upsi_sb s1, s2;
  function new(string name, uvm_component parent);
    super.new(name, parent);
    p1 = new("p1", this);
    p2 = new("p2", this);
    p3 = new("p3", this);
    both = new("both", this);
    lone = new("lone", this);
    e1 = new("e1", this);
    s1 = new("s1", this);
    s2 = new("s2", this);
  endfunction
  function void connect_phase(uvm_phase phase);
    p1.connect(p2);
    p2.connect(s1.imp);
    p3.connect(e1);
    e1.connect(s2.imp);
    both.connect(p2);
    both.connect(s1.imp);
    both.connect(e1);
  endfunction
  task run_phase(uvm_phase phase);
    phase.raise_objection(this);
    p1.write(3);
    p3.write(5);
    both.write(10);
    lone.write(7);
    if (p1.size() == 1 && p2.size() == 1 && p3.size() == 1
        && e1.size() == 1 && s1.imp.size() == 1 && both.size() == 2
        && lone.size() == 0 && s1.total == 13 && s2.total == 15)
      $display("PASS");
    else
      $display("FAIL p1=%0d p2=%0d p3=%0d e1=%0d imp=%0d both=%0d lone=%0d s1=%0d s2=%0d",
        p1.size(), p2.size(), p3.size(), e1.size(), s1.imp.size(),
        both.size(), lone.size(), s1.total, s2.total);
    phase.drop_objection(this);
  endtask
endclass

class sv_upsi_test extends uvm_test;
  `uvm_component_utils(sv_upsi_test)
  sv_upsi_env env;
  function new(string name, uvm_component parent);
    super.new(name, parent);
  endfunction
  function void build_phase(uvm_phase phase);
    env = new("env", this);
  endfunction
endclass

module sv_uvm_port_size_implementations;
  initial run_test("sv_upsi_test");
endmodule
`resetall

// ==== sv_uvm_super_statement_nonvirtual ====
// IEEE 1800-2023 8.15, 8.20: `super.do_copy(rhs);` in an override of a
// virtual method of a UVM library class (IEEE 1800.2-2020 5.3.8.2) runs the
// library method itself, never the override of the object's class: the
// override body runs once per call. Expected values from the LRM and
// Vivado xsim 2025.2.1.
import uvm_pkg::*;

class sv_usn_item extends uvm_object;
  int a;
  int copies;
  function new(string name = "sv_usn_item");
    super.new(name);
  endfunction
  virtual function void do_copy(uvm_object rhs);
    sv_usn_item other;
    super.do_copy(rhs);
    void'($cast(other, rhs));
    a = other.a;
    copies++;
  endfunction
endclass

module sv_uvm_super_statement_nonvirtual;
  initial begin
    static int failures = 0;
    static sv_usn_item x = new("x");
    static sv_usn_item y = new("y");
    y.a = 5;
    x.do_copy(y);
    if (x.a != 5 || x.copies != 1) begin
      failures++; $display("FAIL a=%0d copies=%0d", x.a, x.copies);
    end
    y.a = 9;
    x.do_copy(y);
    if (x.a != 9 || x.copies != 2) begin
      failures++; $display("FAIL a=%0d copies=%0d", x.a, x.copies);
    end
    if (failures == 0) $display("PASS");
  end
endmodule
`resetall

// ==== sv_buffer_gates_z_input ====
// IEEE 1800-2017 28.5, 28.6: buf and an enabled bufif1 drive x for a z
// input; a disabled bufif1 drives z.
`timescale 1ns/1ns
module sv_buffer_gates_z_input;
  logic data;
  logic enable;
  wire buffered;
  wire tristate;
  int failures;

  buf (buffered, data);
  bufif1 (tristate, data, enable);

  initial begin
    data = 1'bz;
    enable = 1'b1;
    #1;
    if (buffered !== 1'bx) failures++;
    if (tristate !== 1'bx) failures++;
    data = 1'b1;
    #1;
    if (buffered !== 1'b1 || tristate !== 1'b1) failures++;
    enable = 1'b0;
    #1;
    if (tristate !== 1'bz) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
`resetall

// ==== sv_language_details_batch43 ====
// IEEE 1800-2017 5.6.1: an escaped identifier names the simple identifier
// with the same characters; A.1.11: empty items; 28.10: an unnamed pullup
// whose terminal is a net; 6.16: writing a zero byte to a string element
// leaves the string unchanged; 13.4.1: `return;` ends a void function;
// 20.6.1: $typename of a built-in type; 18.5.2: a derived class inherits
// its base class's constraints.
`timescale 1ns / 1ns
class base_item;
  rand bit [7:0] b;
  constraint c { b == 8'd5; }
endclass

class derived_item extends base_item;
  rand bit [7:0] b2;
  constraint c2 { b2 == b; }
endclass

;

module sv_language_details_batch43;
  wire pulled;
  pullup (pulled);
  reg \plain ;
  string s;
  int calls;
  derived_item item;
  string type_name;

  function void bump(input int value);
    calls++;
    if (value > 2)
      return;
    calls++;
  endfunction

  initial begin
    item = new;
    plain = 1'b1;
    s = "Test";
    s[1] = 8'h00;
    bump(1);
    bump(5);
    type_name = $typename(logic);
    #1;
    if (!item.randomize()) $display("FAIL randomize");
    else if (item.b != 8'd5 || item.b2 != 8'd5)
      $display("FAIL constraints %0d %0d", item.b, item.b2);
    else if (\plain !== 1'b1) $display("FAIL escaped identifier");
    else if (pulled !== 1'b1) $display("FAIL pullup %b", pulled);
    else if (s != "Test") $display("FAIL string %s", s);
    else if (calls != 3) $display("FAIL calls %0d", calls);
    else if (type_name != "logic") $display("FAIL typename");
    else $display("PASS");
  end;
endmodule
`resetall

// ==== sv_language_details_batch44 ====
// IEEE 1800-2017 10.3.3 and 28.16: rise and fall delays evaluated at run
// time; 10.3: a continuous assignment of a whole unpacked array; 10.4.2: a
// nonblocking assignment of a whole unpacked array; 9.6.2: disabling a named
// block or task that another process executes; 10.9.2: a structure
// parameter given as a keyed assignment pattern; 10.10: an unpacked array
// declaration initialized by a concatenation.
`timescale 1ns / 1ns
package batch44_pkg;
  typedef struct packed {
    int unsigned width;
    int unsigned depth;
  } cfg_t;
endpackage

module sv_language_details_batch44;
  localparam batch44_pkg::cfg_t CFG = '{width: 6, depth: 3};
  localparam batch44_pkg::cfg_t DEF = '{default: 2};

  logic [CFG.width-1:0] sized;
  wire [7:0] rise_delay = 2;
  reg in;
  wire [1:0] out;
  assign #(rise_delay, 1) out[0] = in;

  logic [3:0] source[2];
  logic [3:0] copy[2];
  logic [3:0] later[2];
  assign copy = source;

  int unsigned values[3] = {5, 6, 7};
  int blocked;
  int tasked;

  task slow_task;
    #5 tasked = 1;
  endtask

  initial begin : worker
    #5 blocked = 1;
  end

  initial begin
    tasked = 0;
    blocked = 0;
    in = 0;
    source[0] = 4'd1;
    source[1] = 4'd2;
    #3;
    in = 1;
    later <= source;
    if (later[0] !== 4'bx) $display("FAIL nonblocking early");
    #1;
    if (out[0] !== 1'b0) $display("FAIL rise delay early");
    #2;
    if (out[0] !== 1'b1) $display("FAIL rise delay");
    source[1] = 4'd9;
    #0;
    fork
      slow_task;
      #1 disable slow_task;
    join
    #6;
    if ($bits(sized) != 6 || CFG.depth != 3 || DEF.width != 2)
      $display("FAIL keyed parameter %0d %0d %0d", $bits(sized), CFG.depth,
        DEF.width);
    else if (copy[0] != 4'd1 || copy[1] != 4'd9)
      $display("FAIL array assign %0d %0d", copy[0], copy[1]);
    else if (later[0] != 4'd1 || later[1] != 4'd2)
      $display("FAIL nonblocking array %0d %0d", later[0], later[1]);
    else if (values[0] != 5 || values[2] != 7)
      $display("FAIL concatenation initializer");
    else if (tasked != 0) $display("FAIL task disable");
    else if (blocked != 0) $display("FAIL block disable");
    else $display("PASS");
  end

  initial #2 disable worker;
endmodule
`resetall

// ==== sv_language_details_batch45 ====
// IEEE 1800-2017 7.10: queue `$` indexing and out-of-range queue methods;
// 23.3.3: an output port connected to a concatenation; 21.2.1.3: partially
// unknown hexadecimal digits; 25.5: modport expressions and a modport
// selected by the actual; 12.7: several for-loop initializers and general
// updates, foreach with a skipped dimension; 6.8: generated variable
// initializers; 11.11: min:typ:max.
`timescale 1ns / 1ns
interface batch45_if;
  logic [3:0] raw_in;
  logic [3:0] raw_out;
  modport sink(input .data(raw_in), output .result(raw_out));
endinterface

module batch45_sink(batch45_if.sink port);
  assign port.result = port.data + 4'd1;
endmodule

module batch45_split(input [3:0] value, output [3:0] doubled);
  assign doubled = value << 1;
endmodule

module sv_language_details_batch45;
  localparam int TYPICAL = (1:2:3);
  int queue_values[$];
  logic [3:0] grid[2][3][4];
  int visits;
  logic [1:0] high, low;
  wire [7:0] partial;
  string text;
  batch45_if bus();
  batch45_sink sink(.port(bus.sink));
  batch45_split split(.value(4'd3), .doubled({high, low}));
  assign partial[3:0] = 4'h5;

  for (genvar g = 0; g < 2; g++) begin : gen
    int seed = g + 10;
  end

  initial begin
    int popped, sum_i, sum_j;
    bus.raw_in = 4'd6;
    queue_values = '{1, 2, 3};
    queue_values[$] = 7;
    queue_values.delete(9);
    queue_values.insert(-1, 5);
    popped = queue_values[$ - 1];
    visits = 0;
    foreach (grid[i, , k]) visits++;
    sum_i = 0;
    sum_j = 0;
    for (int i = 0, j = 10; i < 3; i++, j -= 2) begin
      sum_i += i;
      sum_j += j;
    end
    #1;
    text = $sformatf("%h", partial);
    if (queue_values.size() != 3 || queue_values[2] != 7 || popped != 2)
      $display("FAIL queue %0d %0d", queue_values.size(), popped);
    else if ({high, low} != 4'd6) $display("FAIL concatenation port");
    else if (text != "z5") $display("FAIL hex %s", text);
    else if (bus.raw_out != 4'd7) $display("FAIL modport expression");
    else if (visits != 8) $display("FAIL foreach %0d", visits);
    else if (sum_i != 3 || sum_j != 24) $display("FAIL for %0d %0d", sum_i, sum_j);
    else if (gen[1].seed != 11) $display("FAIL generated initializer");
    else if (TYPICAL != 2) $display("FAIL min:typ:max");
    else $display("PASS");
  end
endmodule
`resetall

// ==== sv_language_details_batch46 ====
// IEEE 1800-2017 23.3.3.5: multidimensional interface instance arrays;
// 25.5: a non-ANSI interface port; 25.10: a parameter read through an
// interface port in a constant expression; 6.20.5: a specparam used as a
// constant; 7.10.1: queue slices and string queue methods; 9.7: process
// status; 10.9.1: an index-keyed array pattern; 13.4.1: a static void
// function called as a statement; 17.9.1 of IEEE 1364-2005 and Annex N:
// $random with a seed.
`timescale 1ns / 1ns
interface batch46_if;
  localparam int WIDTH = 6;
  logic [3:0] value;
endinterface

module batch46_reader(port);
  batch46_if port;
  localparam int DOUBLE = port.WIDTH * 2;
  logic [DOUBLE-1:0] wide;
  assign wide = {DOUBLE{1'b1}};
endmodule

class batch46_counter;
  static int total;
  static function void bump(int by);
    total += by;
  endfunction
endclass

module sv_language_details_batch46;
  specparam DELAY = 3;
  batch46_if grid[2][3]();
  batch46_if single();
  batch46_reader reader(single);
  int values[$];
  int slice[$];
  string words[$];
  string first_word;
  int keyed[4];
  integer seed;
  integer drawn;
  process handle;

  initial begin
    grid[1][2].value = 4'd9;
    grid[0][1].value = 4'd3;
    values = '{1, 2, 3, 4, 5};
    slice = values[1:3];
    words.push_back("alpha");
    words.push_back("beta");
    first_word = words.pop_front();
    keyed = '{2: 7, default: 1};
    batch46_counter::bump(4);
    batch46_counter::bump(5);
    seed = 1;
    drawn = $random(seed);
    handle = process::self();
    #DELAY;
    if (grid[1][2].value != 4'd9 || grid[0][1].value != 4'd3)
      $display("FAIL interface array");
    else if ($bits(reader.wide) != 12 || reader.wide != 12'hfff)
      $display("FAIL interface port parameter");
    else if ($time != 3) $display("FAIL specparam delay");
    else if (slice.size() != 3 || slice[0] != 2 || slice[2] != 4)
      $display("FAIL queue slice");
    else if (first_word != "alpha" || words.size() != 1 || words[0] != "beta")
      $display("FAIL string queue");
    else if (keyed[2] != 7 || keyed[0] != 1 || keyed[3] != 1)
      $display("FAIL keyed pattern");
    else if (batch46_counter::total != 9) $display("FAIL static function");
    else if (seed != 32'h00010dce || drawn != 32'h80010e00)
      $display("FAIL seeded random %h %h", seed, drawn);
    else if (handle.status() != process::RUNNING)
      $display("FAIL process status");
    else $display("PASS");
  end
endmodule
`resetall

// ==== sv_language_details_batch47 ====
// IEEE 1800-2017 10.9.2: type-keyed structure patterns; 8.8: a typed
// constructor with a named argument; 8.26.3: an interface class extending
// two interface classes and a typedef inherited from one; 11.5.1: writes
// through out-of-range and run-time selects; 7.5.1: a local dynamic array
// sized by `new[n]`; 9.7: a method of `process::self()`; 23.3.3: an
// unconnected input port net floats.
`timescale 1ns / 1ns
interface class batch47_left;
  typedef int count_t;
  pure virtual function count_t left_count();
endclass

interface class batch47_right;
  pure virtual function int right_count();
endclass

interface class batch47_both extends batch47_left, batch47_right;
  pure virtual function count_t both_count();
endclass

class batch47_counter implements batch47_both;
  virtual function int left_count();
    return 1;
  endfunction
  virtual function int right_count();
    return 2;
  endfunction
  virtual function int both_count();
    return 3;
  endfunction
endclass

class batch47_base;
  int value;
  function new(int start = 1);
    value = start;
  endfunction
endclass

class batch47_derived extends batch47_base;
  function new(int start = 5);
    super.new(start + 10);
  endfunction
endclass

module batch47_floating(input wire in, output logic seen);
  initial #1 seen = (in === 1'bz);
endmodule

module sv_language_details_batch47;
  typedef struct { int a; int b; logic [3:0] c; } triple_t;
  triple_t triple;
  logic [6:0] grid[4];
  logic floating_seen;
  batch47_floating floating(.seen(floating_seen));

  task automatic sized(int count, output int result);
    int values[] = new[count];
    result = values.size();
  endtask

  initial begin
    batch47_counter counter;
    batch47_both both;
    batch47_left left;
    batch47_right right;
    batch47_base built;
    bit [5:0] narrow;
    int row, column, dynamic_size;
    counter = new;
    both = counter;
    left = both;
    right = both;
    built = batch47_derived::new(.start(2));
    triple = '{default: 0, int: 7};
    narrow = '0;
    narrow[8:4] = 5'b10001;
    grid[2] = '0;
    row = 2;
    column = 3;
    grid[row][column] = 1'b1;
    sized(4, dynamic_size);
    process::self().srandom(7);
    #2;
    if (both.both_count() + left.left_count() + right.right_count() != 6)
      $display("FAIL interface classes");
    else if (built.value != 12) $display("FAIL typed constructor");
    else if (triple.a != 7 || triple.b != 7 || triple.c != 4'd0)
      $display("FAIL type-keyed pattern");
    else if (narrow != 6'b010000) $display("FAIL out-of-range write");
    else if (grid[2] != 7'b0001000) $display("FAIL element bit write");
    else if (dynamic_size != 4) $display("FAIL new[n] initializer");
    else if (floating_seen !== 1'b1) $display("FAIL floating input");
    else $display("PASS");
  end
endmodule
`resetall

// ==== sv_language_details_batch49 ====
// IEEE 1800-2017 6.12.2: real and integral values converted in conditional
// alternatives, assignment patterns, port connections and compound
// assignments; 11.4.11: a real conditional with an unknown condition;
// 11.4.2: `++`/`--` of a real as an expression; 11.8.1: a signed operand of
// an unsigned compound assignment; 6.11: bitwise operators on time;
// 6.20.2: range queries of an untyped localparam; 6.20.3: a type parameter
// bound to real; 6.18: a typedef of string; 8.20: virtual task dispatch;
// 13.5: a string formal passed on between class methods; 15.4: a module
// semaphore initialized by new.
`timescale 1ns / 1ns
module batch49_to_int(input logic [3:0] value, output real doubled);
  assign doubled = value * 2;
endmodule

module batch49_typed #(parameter type T = int) (output real seen);
  T held = 1.5;
  assign seen = held;
endmodule

class batch49_base;
  int hits;
  virtual task touch();
    hits = 1;
  endtask
endclass

class batch49_derived extends batch49_base;
  string label;
  task touch();
    hits = 2;
  endtask
  function void name(string text);
    store(text);
  endfunction
  function void store(string text);
    label = text;
  endfunction
endclass

module sv_language_details_batch49;
  typedef struct packed { shortint a; byte b; } pair_t;
  typedef string text_t;
  localparam narrow = 16'b1010;
  real from_port, typed_value, chosen, unknown_same, stepped;
  real reals[];
  int ints[2];
  pair_t pair;
  integer scaled;
  reg [7:0] widened;
  reg signed [3:0] minus_one;
  reg unknown;
  time stamp;
  text_t text = "Yo";
  semaphore lock = new(1);
  batch49_to_int convert (.value(7.4), .doubled(from_port));
  batch49_typed #(.T(real)) typed (.seen(typed_value));

  initial begin
    batch49_base handle;
    batch49_derived derived;
    int failures;
    derived = new;
    handle = derived;
    handle.touch();
    derived.name("abc");
    unknown = 1'bx;
    chosen = 1'b1 ? 6 : 0.5;
    unknown_same = unknown ? 3 : 3.0;
    reals = '{1, 2, 3};
    ints = '{1.7, -2.5};
    pair = '{1, 2.0};
    scaled = 5;
    scaled -= 2.0;
    widened = 4;
    minus_one = -1;
    widened += minus_one;
    stepped = 19.5;
    stepped = --stepped + stepped++;
    stamp = 64'd12;
    lock.get(1);
    #1;
    failures = 0;
    if (chosen != 6.0 || unknown_same != 3.0) failures++;
    if (reals[2] != 3.0 || ints[0] != 2 || ints[1] != -3) failures++;
    if (pair.a != 1 || pair.b != 2) failures++;
    if (scaled != 3 || widened != 19) failures++;
    if (stepped != 37.0) failures++;
    if ((stamp & 64'd4) != 4 || (stamp % 5) != 2) failures++;
    if ($left(narrow) != 15 || $high(narrow) != 15) failures++;
    if (typed_value != 1.5 || from_port != 14.0) failures++;
    if (text.len() != 2 || derived.label != "abc") failures++;
    if (handle.hits != 2) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule
`resetall

// ==== sv_language_details_batch50 ====
// IEEE 1800-2017 8.20: virtual and non-virtual class functions, super.;
// 8.7: constructor chains, property initializer order and omitted
// constructor arguments; 8.10: static class functions; 7.5, 7.10: dynamic
// array and queue properties used in methods and through a handle;
// 18.5: randomization of a 32-bit property bounded by its constraints;
// 5.7.1: an unsized fill literal compared with a sized value and filling
// an input port; 11.6.1: a constant shift evaluated at its context width;
// 18.4, 18.6.1, 18.7, 18.11: enumerated random properties, enumeration
// literals in constraints, `randomize()` with inline constraints inside a
// method and a listed non-rand property; 8.23: a nested class reading a
// static property of its enclosing class; 27.4: genvar steps with `*=`;
// 6.20.2: a signed parameter without a range; 21.2.1.3: `%d` of a real;
// 13.3: copy-out to a two-state actual; 11.4.2: `x++` in a condition of a
// constant-argument function; 9.4.1: an unknown delay is zero.
`timescale 1ns / 1ns
class batch50_shape;
  int sides = 0;
  int scale = sides + 10;
  function new(int s = 3);
    sides = s;
  endfunction
  virtual function int area();
    return sides;
  endfunction
  function int kind();
    return 1;
  endfunction
endclass

class batch50_square extends batch50_shape;
  int doubled = sides * 2;
  function new(int side);
    super.new(4);
    doubled = doubled + side;
  endfunction
  virtual function int area();
    return 100 + super.area();
  endfunction
  function int kind();
    return 2;
  endfunction
endclass

class batch50_bag;
  int items[];
  int pending[$];
  int total;
  function new(int count, int first = 7, int step = 1);
    items = new[count];
    foreach (items[i]) items[i] = first + i * step;
    pending.push_back(first);
  endfunction
  function int sum();
    int result = 0;
    foreach (items[i]) result += items[i];
    return result + pending.size();
  endfunction
  static function int twice(int value);
    return value * 2;
  endfunction
endclass

typedef enum bit [2:0] { B50_RED, B50_GREEN, B50_BLUE, B50_BLACK = 6 } b50_color_t;

class batch50_painter;
  rand b50_color_t color;
  rand int level;
  int fixed_level;
  constraint not_black_c { color != B50_BLACK; }
  function int roll();
    return this.randomize() with { level > 2 && level < 5; };
  endfunction
  function int fix();
    return randomize(fixed_level) with { fixed_level == 9; };
  endfunction
endclass

class batch50_outer;
  static int count = 40;
  class inner_c1;
    static function int bump();
      ++count;
      return count;
    endfunction
  endclass
endclass

module batch50_port_fill(input [3:0] x, output [3:0] y);
  assign y = x;
endmodule

class batch50_bounded;
  rand int value;
  constraint range_c { value > 1000; value < 1010; }
endclass

module sv_language_details_batch50;
  parameter signed b50_narrow = 4'd15;
  wire [3:0] b50_filled;
  int b50_genvar_sum;
  bit [11:0] b50_two_state;
  batch50_port_fill b50_fill_u('1, b50_filled);
  for (genvar g = 1; g < 16; g *= 2) begin : b50_steps
    initial b50_genvar_sum += g;
  end

  task automatic b50_copy(output logic [7:0] value);
    value = 8'b0x0z0111;
  endtask

  function automatic int b50_after_update(int x);
    int r;
    r = (x++ > 0);
    return x;
  endfunction

  initial begin
    batch50_shape shape;
    batch50_square square;
    batch50_bag bag;
    batch50_bounded bounded;
    reg [7:0] shifted;
    int failures;
    failures = 0;
    square = new(5);
    shape = square;
    if (shape.area() != 104 || shape.kind() != 1 || square.kind() != 2)
      failures++;
    if (square.sides != 4 || square.scale != 10 || square.doubled != 13)
      failures++;
    bag = new(3, , 2);
    if (bag.sum() != 28 || bag.items.size() != 3 || bag.items[2] != 11)
      failures++;
    bag.items[0] = 1;
    bag.pending.push_back(5);
    if (bag.sum() != 23 || bag.pending.pop_front() != 7) failures++;
    if (batch50_bag::twice(21) != 42) failures++;
    bounded = new;
    repeat (5) begin
      if (!bounded.randomize()) failures++;
      if (bounded.value <= 1000 || bounded.value >= 1010) failures++;
    end
    if (4'hf !== '1 || !(8'hff === '1)) failures++;
    shifted = 1'b1 << 3;
    if (shifted != 8) failures++;
    begin
      static batch50_painter painter = new;
      string text;
      integer unknown_delay;
      repeat (8) begin
        if (painter.roll() != 1) failures++;
        if (painter.color == B50_BLACK || painter.color > B50_BLUE
            || painter.level < 3 || painter.level > 4) failures++;
      end
      if (painter.fix() != 1 || painter.fixed_level != 9) failures++;
      if (batch50_outer::inner_c1::bump() != 41) failures++;
      if ($bits(b50_narrow) != 4 || b50_narrow != -1) failures++;
      text = $sformatf("%0d", 2.6);
      if (text != "3") failures++;
      b50_copy(b50_two_state);
      if (b50_two_state !== 12'b000000000111) failures++;
      if (b50_after_update(5) != 6) failures++;
      unknown_delay = 'x;
      #(unknown_delay);
      #1;
      if (b50_filled !== 4'b1111 || b50_genvar_sum != 15) failures++;
    end
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule
`resetall

// ==== sv_language_details_batch51 ====
// IEEE 1800-2017 7.4.1: packed arrays of packed structures, their members
// through constant and runtime indices, and as ports; 10.9.1: assignment
// patterns for packed arrays (positional, keyed, default, nested) and for a
// multidimensional packed member; 12.7.3: foreach with every loop variable
// omitted; 27.4: a genvar hiding a module variable of its name; 23.8: a
// function of a module instance called as a statement; 23.2.2.3: an output
// net port's initializer; 8.26: a class handle passed as the interface
// class it implements; 6.20.1: an element of an unpacked array parameter;
// 11.8.2: a size cast extended as unsigned in an unsigned expression;
// 9.6.2: disabling the block of a sibling fork branch; 28.9: cmos.
`timescale 1ns / 1ns
typedef struct packed { logic [3:0] hi_c2; logic [3:0] lo_c3; } b51_pair_t;

interface class b51_named;
  pure virtual function int id();
endclass

class b51_item implements b51_named;
  virtual function int id();
    return 51;
  endfunction
endclass

class b51_holder;
  b51_named held;
  function void hold(b51_named value);
    held = value;
  endfunction
endclass

module b51_invert(output b51_pair_t [1:0] o, input b51_pair_t [1:0] i);
  assign o = ~i;
endmodule

module b51_counter(output wire tie = 1'b1);
  parameter int sizes[3:1] = '{10, 20, 30};
  localparam int first = sizes[1];
  int count;
  function void bump(int by);
    count += by;
  endfunction
endmodule

module sv_language_details_batch51;
  b51_pair_t [1:0] pairs, inverted;
  struct packed { int x; bit [2:0][3:0] y; } nested;
  logic [3:0][3:0] keyed;
  integer slot;
  integer seen[0:3];
  localparam [31:0] b51_cast = 4'(6'sh3f) + 'd0;
  wire tie;
  wire cmos_out;
  reg cmos_in = 1'b0, cmos_n = 1'b1, cmos_p = 1'b1;
  cmos (cmos_out, cmos_in, cmos_n, cmos_p);
  b51_invert b51_invert_u(.o(inverted), .i(pairs));
  b51_counter b51_counter_u(.tie(tie));
  for (genvar slot = 0; slot < 4; slot++) begin : b51_slots
    initial seen[slot] = slot * 10;
  end

  initial begin
    int failures;
    int index;
    int iterations;
    b51_item item;
    b51_holder holder;
    failures = 0;
    pairs = '0;
    pairs[1].lo_c3 = 4'h5;
    pairs[0].hi_c2 = 4'ha;
    index = 1;
    pairs[index].hi_c2 = 4'h3;
    if (pairs !== 16'h35a0 || pairs[index].lo_c3 !== 4'h5) failures++;
    keyed = '{0: 4'h1, 3: 4'h2, default: 4'hf};
    if (keyed !== 16'h2ff1) failures++;
    nested = '{1, '{4, 5, 6}};
    if (nested !== 44'h00000001456 || nested.y[1] !== 4'h5) failures++;
    iterations = 0;
    foreach (seen[]) iterations++;
    if (iterations != 0) failures++;
    b51_counter_u.bump(3);
    b51_counter_u.bump(4);
    if (b51_counter_u.count != 7) failures++;
    item = new;
    holder = new;
    holder.hold(item);
    if (holder.held.id() != 51) failures++;
    if (b51_counter_u.first != 30 || b51_cast != 32'h0000000f) failures++;
    fork
      begin : b51_victim
        forever #1;
      end
      begin
        #2 disable b51_victim;
      end
    join
    #1;
    if (inverted !== 16'hca5f || tie !== 1'b1 || cmos_out !== 1'b0) failures++;
    if (seen[0] != 0 || seen[3] != 30 || slot !== 'x) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule
`resetall

// ==== sv_language_details_batch52 ====
// IEEE 1800-2017 13.4.3: constant functions returning strings, with
// enumeration methods (6.19.5) written without parentheses;
// 25.9: virtual-interface tasks and functions dispatched to the selected
// instance, and bit- and part-selects of a member written through the
// handle; 25.5.4: modport expressions naming signals of a nested interface;
// 12.5: a case statement with a string selector; 6.16: string methods
// without parentheses and casts between strings and vectors; 8.10: a static
// class function named without parentheses; 8.7: `super.new` with a call
// argument; 18.13.3: `srandom` of an object; 7.10.2.4: `void'` of a queue
// pop; 6.18: a typedef local to a block; 6.19.5: `name` of a structure
// member; 10.3: continuous assignment to a member of an unpacked structure;
// 6.20.2: a member of a structure-typed parameter; 11.4.2: increment of an
// array element inside an expression.
`timescale 1ns / 1ns
interface b52_bus;
  logic [7:0] data;
  int calls;
  task automatic put(input logic [7:0] value);
    data = value;
    calls++;
  endtask
  function automatic logic [7:0] doubled();
    return data * 2;
  endfunction
endinterface

interface b52_inner;
  logic [7:0] val;
endinterface

interface b52_outer;
  b52_inner inner ();
  modport mp(output .w(inner.val), input .r(inner.val));
endinterface

module b52_writer(b52_outer.mp port);
  assign port.w = 8'h5a;
endmodule

typedef enum logic [1:0] { B52_IDLE, B52_RUN, B52_DONE } b52_state_t;
typedef struct packed { int a_c4; int b_c5; } b52_pair_t;
typedef struct { logic [3:0] lo_c8; logic [3:0] hi_c7; } b52_halves_t;
typedef struct { b52_state_t state; int count_c6; } b52_status_t;

class b52_base;
  int value;
  function new(int v);
    value = v;
  endfunction
endclass

class b52_derived extends b52_base;
  static function int seed();
    return 7;
  endfunction
  function new(int v);
    super.new(seed() + v);
  endfunction
endclass

class b52_random;
  rand bit [15:0] value;
endclass

module sv_language_details_batch52;
  parameter b52_pair_t b52_pair = '{a_c4: 3, b_c5: 4};
  localparam int b52_sum = b52_pair.a_c4 + b52_pair.b_c5;

  function automatic string b52_label(int count_c6);
    string text = "n";
    for (int i = 0; i < count_c6; i++) text = {text, "x"};
    return text;
  endfunction
  function automatic b52_state_t b52_after_two();
    b52_state_t state;
    state = B52_IDLE;
    return state.next.next;
  endfunction
  function automatic string b52_state_name(b52_state_t state);
    return state.name;
  endfunction

  localparam string b52_text = b52_label(3);
  localparam b52_state_t b52_last = b52_after_two();
  localparam string b52_run_name = b52_state_name(B52_RUN);

  b52_bus bus0 ();
  b52_bus bus1 ();
  b52_outer outer ();
  b52_writer writer (.port(outer));
  b52_halves_t halves;
  logic [7:0] b52_source = 8'h3c;
  assign halves.lo_c8 = b52_source[3:0];
  assign halves.hi_c7 = b52_source[7:4];

  initial begin
    virtual b52_bus handle;
    b52_derived derived;
    b52_random first, second;
    b52_status_t status;
    string word;
    bit [23:0] packed_word;
    int queue[$];
    int counts[2];
    int failures;
    int result;
    failures = 0;
    if (b52_text != "nxxx") failures++;
    if (b52_last != B52_DONE || b52_run_name != "B52_RUN") failures++;
    if (b52_sum != 7) failures++;

    handle = bus1;
    handle.put(8'h21);
    handle = bus0;
    handle.put(8'h10);
    if (bus0.data != 8'h10 || bus1.data != 8'h21 || bus1.calls != 1) failures++;
    handle = bus1;
    if (handle.doubled() != 8'h42) failures++;
    handle.data[3:0] = 4'hf;
    handle.data[7] = 1'b1;
    if (bus1.data !== 8'haf) failures++;

    word = "run";
    case (word)
      "idle": result = 1;
      "run": result = 2;
      default: result = 3;
    endcase
    if (result != 2 || word.toupper != "RUN" || word.len != 3) failures++;
    packed_word = 24'(word);
    if (packed_word != 24'h72756e) failures++;
    word = string'(packed_word);
    if (word != "run") failures++;
    if (b52_derived::seed != 7) failures++;

    derived = new(1);
    if (derived.value != 8) failures++;

    first = new;
    second = new;
    first.srandom(52);
    second.srandom(52);
    if (!first.randomize() || !second.randomize()) failures++;
    if (first.value != second.value) failures++;

    queue = '{1, 2, 3};
    void'(queue.pop_front());
    if (queue.size() != 2 || queue[0] != 2) failures++;

    begin
      typedef logic [5:0] b52_local_t;
      b52_local_t local_value;
      local_value = '1;
      if ($bits(local_value) != 6 || local_value != 6'h3f) failures++;
    end

    status.state = B52_RUN;
    if (status.state.name() != "B52_RUN") failures++;

    counts = '{0, 0};
    result = counts[1]++ + 10;
    if (result != 10 || counts[1] != 1) failures++;

    #1;
    if (halves.lo_c8 != 4'hc || halves.hi_c7 != 4'h3) failures++;
    if (outer.inner.val != 8'h5a) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule
`resetall

// ==== sv_language_details_batch53 ====
// IEEE 1800-2017 6.20.2: unpacked-array parameters, overridden per instance
// by an array actual; 10.9.2: unpacked arrays of structures initialized by
// positional, member-keyed and default patterns; 8.25: a constant of a
// specialized parameterized class (`C#(7)::v`); 8.4: a member of a
// structure-typed class property read and written through the handle;
// 10.4.2: a nonblocking assignment to a concatenation of variables; 6.16.8:
// string `compare` as a signed result; 11.4.11: a conditional operator with
// an unknown condition merging z operands to x.
`timescale 1ns / 1ns
typedef struct { int a_c9; int b_c10; } b53_pair_t;
typedef struct packed { logic [3:0] hi_c11; logic [3:0] lo_c12; } b53_nibbles_t;

class b53_scaled #(int N = 1);
  localparam int v = N * 3;
endclass

class b53_holder;
  b53_nibbles_t cfg;
endclass

module b53_table #(parameter int weights[3] = '{1, 2, 3});
  localparam int total = weights[0] + weights[1] + weights[2];
  int sum;
  initial sum = weights[0] + weights[1] + weights[2];
endmodule

module sv_language_details_batch53;
  localparam b53_pair_t pairs[3] = '{'{1, 2}, '{a_c9: 3, b_c10: 4}, '{default: 5}};
  localparam int scaled = b53_scaled#(7)::v;

  b53_table defaults ();
  b53_table #(.weights('{10, 20, 30})) overridden ();

  logic [3:0] high_part, low_part;
  logic clk = 1'b0;
  always @(posedge clk) {high_part, low_part} <= 8'ha5;

  initial begin
    b53_holder holder;
    string left_word, right_word;
    logic select_bit;
    logic [1:0] merged;
    int failures;
    failures = 0;
    if (pairs[0].a_c9 != 1 || pairs[1].b_c10 != 4 || pairs[2].a_c9 != 5) failures++;
    if (scaled != 21) failures++;

    holder = new;
    holder.cfg = 8'h00;
    holder.cfg.hi_c11 = 4'h9;
    holder.cfg.lo_c12 = 4'h3;
    if (holder.cfg !== 8'h93 || holder.cfg.hi_c11 !== 4'h9) failures++;

    left_word = "abc";
    right_word = "abd";
    if (left_word.compare(right_word) >= 0) failures++;
    if (right_word.compare(left_word) <= 0) failures++;

    select_bit = 1'bx;
    merged = select_bit ? 2'bzz : 2'bzz;
    if (merged !== 2'bxx) failures++;

    #1 clk = 1'b1;
    #1;
    if (high_part !== 4'ha || low_part !== 4'h5) failures++;
    if (defaults.sum != 6 || overridden.sum != 60) failures++;
    if (defaults.total != 6 || overridden.total != 60) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule
`resetall

// ==== sv_language_details_batch54 ====
// IEEE 1800-2017 11.6.1: operands of a constant expression take the width of
// the whole expression before their operators apply; 6.20.2: a parameter
// without a type has the width of its value; 11.2.1, 20.8.2: real math
// functions in constant expressions; 11.4.2: constant division by zero is x;
// 9.4.2.2: `@*` with no readable signals never runs; 20.6.2: `$bits` of a
// type parameter and of another instance's typedef; 23.6: a member of a
// packed structure signal and a generate-block local parameter named
// hierarchically; 10.10: unpacked array concatenations assigned to a fixed
// array and to a slice; 10.3, 10.4.2: continuous and nonblocking slice
// copies; 7.5.1: `new[n](q)` with a queue initializer; 11.5.1: an output
// port connected to a partly out-of-range select.
`timescale 1ns / 1ns
typedef struct packed { logic [3:0] hi_c13; logic [3:0] lo_c14; } b54_pair_t;

interface b54_types #(parameter type T = logic) ();
  typedef logic [6:0] word_t;
  localparam int TW = $bits(T);
endinterface

module b54_holder;
  b54_pair_t pair = 8'h5a;
endmodule

module b54_pass(input [1:0] i, output [1:0] o);
  assign o = i;
endmodule

module sv_language_details_batch54;
  localparam int b54_wide = 3'd4 * 3'd4 * 2 + 3'd3;
  localparam b54_two = 2'b11;
  localparam b54_sum = b54_two + b54_two;
  localparam real b54_root = $sqrt(16.0);
  localparam real b54_power = $pow(2.0, 10.0);
  localparam [7:0] b54_quotient = 8'd7 / 8'd0;
  localparam real b54_infinite = 1.0 / 0.0;

  if (1) begin : b54_block
    localparam int LOCAL = b54_wide + 1;
  end

  b54_types #(.T(int)) types ();
  b54_holder holder ();

  logic [3:0] b54_count = 0;
  always @* b54_count = b54_count + 1;

  reg [1:0] drive = 2'b10;
  wire [7:0] spill;
  b54_pass clipped (.i(drive), .o(spill[8:7]));

  int fixed[0:3];
  int part[0:5];
  int moved[0:3];
  wire [7:0] lanes[0:2];
  logic [7:0] lane_value = 8'h11;
  assign lanes[1:2] = {lane_value, 8'h22};
  logic clk = 0;
  always @(posedge clk) moved[1:3] <= moved[0:2];

  initial begin
    int queue[$];
    int dynamic[];
    int failures;
    failures = 0;
    if (b54_wide != 35 || b54_sum != 2 || $bits(b54_sum) != 2) failures++;
    if (b54_root != 4.0 || b54_power != 1024.0) failures++;
    if (b54_quotient !== 8'hxx || b54_infinite <= 1.0e300) failures++;
    if (b54_block.LOCAL != 36) failures++;
    if (types.TW != 32 || $bits(types.word_t) != 7) failures++;
    if (holder.pair.hi_c13 != 4'h5 || $bits(holder.pair.lo_c14) != 4) failures++;

    fixed = {1, 2, 3, 4};
    part = '{default: 0};
    part[1:4] = {fixed[2:3], 7, 8};
    if (fixed[3] != 4 || part[1] != 3 || part[4] != 8 || part[5] != 0)
      failures++;

    queue = '{5, 6};
    dynamic = new[2](queue);
    if (dynamic.size() != 2 || dynamic[1] != 6) failures++;

    moved = '{1, 2, 3, 4};
    #1 clk = 1;
    #1;
    if (moved[0] != 1 || moved[1] != 1 || moved[3] != 3) failures++;
    if (lanes[1] !== 8'h11 || lanes[2] !== 8'h22) failures++;
    if (spill[7] !== 1'b0 || b54_count !== 4'd0) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule
`resetall
