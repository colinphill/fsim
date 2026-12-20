// fsim: top=m45_sv_generate_scope_hiding top=top top=sv_generate_interfaces_and_upward_names top=sv_generate_references top=be_sv_hierarchical_mailbox_semaphore top=sv_hierarchical_calls top=sv_hierarchical_real_generate_element top=top_c2 top=be_sv_interface_port_task_shadowed_static top=be_sv_interface_port_task_specialization top=top_c3 top=top_c4 top=top_c5 top=sv_nested_default_packed_members_20261127 top=top_c6 top=sv_nonblocking_struct_members top=top_c7 top=top_c8 top=be_sv_packed_struct_member_element top=sv_pattern_files_and_production_defaults
// SPDX-License-Identifier: Apache-2.0
// Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== m45_sv_generate_scope_hiding ====
// IEEE 1800-2023 27.3, 6.21, 13.4.1: a declaration of a generate block hides
// a module declaration of the same name within the block, for every kind
// of storage: an unpacked structure (`s`), a string (`t`), a queue (`q`),
// and a function (`f`) whose result is a structure of another type than
// the hidden function's (the block's `f` sets its result's members by
// name). The module's own objects keep their values. Values verified on
// Vivado xsim 2025.2.1.
module m45_sv_generate_scope_hiding;
  typedef struct { int a; } gsh_a_t;
  typedef struct { int c; int a; } gsh_c_t;
  gsh_a_t s;
  string t = "outer";
  int q[$] = '{1};
  function gsh_a_t f(); f.a = 3; endfunction
  int inner_c, inner_a, inner_q, f_c, f_a;
  string inner_t;
  if (1) begin : g
    gsh_c_t s;
    string t = "inner";
    int q[$] = '{4, 5};
    function gsh_c_t f(); f.c = 17; f.a = 5; endfunction
    initial begin
      gsh_c_t r;
      s.c = 7; s.a = 8;
      r = f();
      #1;
      inner_c = s.c; inner_a = s.a; inner_t = t; inner_q = q.size();
      f_c = r.c; f_a = r.a;
    end
  end
  initial begin
    gsh_a_t m;
    s.a = 3;
    m = f();
    #2;
    if (inner_c == 7 && inner_a == 8 && inner_t == "inner" && inner_q == 2
        && f_c == 17 && f_a == 5 && s.a == 3 && t == "outer" && q.size() == 1
        && m.a == 3)
      $display("PASS");
    else
      $display("FAIL c=%0d a=%0d t=%s q=%0d fc=%0d fa=%0d s.a=%0d t=%s q=%0d m.a=%0d",
        inner_c, inner_a, inner_t, inner_q, f_c, f_a, s.a, t, q.size(), m.a);
  end
endmodule


// ==== sv_generate_interface_port_actual_20261207 ====
// IEEE 1800-2017 25.3, 27.4, 6.10: an interface instance declared in a
// generate block names itself in that block's scope; a module instance of
// the same block given it as an interface port actual, by position or by
// name, binds that instance (each generated block its own) and declares no
// implicit net. Expected values from Vivado xsim 2025.2.1.
interface gen_bus_if;
  logic [7:0] d;
  function automatic logic [7:0] plus(input logic [7:0] k);
    return d + k;
  endfunction
endinterface

module gen_writer(gen_bus_if b);
  initial b.d = 8'd10;
endmodule

module gen_reader(gen_bus_if b, output logic [7:0] q);
  initial #1 q = b.plus(8'd3);
endmodule

module top;
  logic [7:0] q [0:2];
  for (genvar i = 0; i < 3; i++) begin : g
    gen_bus_if bi();
    gen_writer w(bi);
    gen_reader r(.b(bi), .q(q[i]));
    initial #2 bi.d = bi.d + i;
  end
  initial begin
    #3;
    if (q[0] !== 8'd13 || q[1] !== 8'd13 || q[2] !== 8'd13)
      $display("FAIL q %0d %0d %0d", q[0], q[1], q[2]);
    else if (g[0].bi.d !== 8'd10 || g[1].bi.d !== 8'd11 || g[2].bi.d !== 8'd12)
      $display("FAIL d %0d %0d %0d", g[0].bi.d, g[1].bi.d, g[2].bi.d);
    else
      $display("PASS");
  end
endmodule


// ==== sv_generate_interfaces_and_upward_names ====
// IEEE 1800-2017 25.3 and 27.4: members of an interface instance declared in
// a generate block, driven by continuous and procedural assignments in the
// block; 23.8: functions of module instance array elements called by
// hierarchical name, and an upward name that begins with an enclosing
// module's name.
interface flag_if;
  logic value;
  int count;
endinterface

module slot;
  int stored = 0;
  function automatic int put(input int value);
    stored = value;
    return value;
  endfunction
endmodule

module holder;
  int marker = 41;
  slot slots[1:0]();
  leaf_reader reader();
endmodule

module leaf_reader;
  int seen = 0;
  initial seen = holder.marker + 1;
endmodule

module sv_generate_interfaces_and_upward_names;
  holder h();

  if (1) begin : g
    flag_if bus();
    assign bus.value = 1'b1;
    initial bus.count = 7;
  end

  initial begin
    static int failures = 0;
    void'(h.slots[0].put(5));
    void'(h.slots[1].put(9));
    #1;
    if (g.bus.value !== 1'b1) failures++;
    if (g.bus.count != 7) failures++;
    if (h.slots[0].stored != 5 || h.slots[1].stored != 9) failures++;
    if (h.reader.seen != 42) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule


// ==== sv_generate_references ====
// IEEE 1800-2017 27.4 and 23.6: variables and instance parameters of loop
// generate blocks referenced by constant index (`row[1].col[2].tap`), and
// 23.8/23.10: a defparam whose first name is the enclosing generate block.
module leaf;
  parameter int P = 0;
endmodule

module sv_generate_references;
  logic [7:0] source = 8'b1010_0110;

  for (genvar r = 0; r < 2; r = r + 1) begin : row
    logic [3:0] nibble;
    for (genvar c = 0; c < 4; c = c + 1) begin : col
      wire tap = source[r * 4 + c];
    end
    assign nibble = {col[3].tap, col[2].tap, col[1].tap, col[0].tap};
  end

  for (genvar i = 0; i < 2; i = i + 1) begin : inst
    leaf m();
    defparam inst[i].m.P = 10 + i;
  end

  initial begin
    static int failures = 0;
    #1;
    if (row[0].nibble !== 4'b0110) failures++;
    if (row[1].nibble !== 4'b1010) failures++;
    if (row[1].col[3].tap !== 1'b1) failures++;
    if (row[0].col[0].tap !== 1'b0) failures++;
    if (inst[0].m.P != 10) failures++;
    if (inst[1].m.P != 11) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule


// ==== be_sv_hierarchical_mailbox_semaphore ====
// IEEE 1800-2023 15.3, 15.4, 23.6, 23.8: the methods of a mailbox or
// semaphore another scope declares are called through a hierarchical name,
// as statements (u.mb.put, u.g.sm.put, top.box.get from below) and in
// expressions (u.g.sm.try_get, u.mb.num). The mailbox's element type is the
// declaring instance's: u is child #(.W(12)), so the mailbox holds 12-bit
// messages although W defaults to 4. (Vivado xsim 2025.2.1 prints PASS.)
module child #(parameter int W = 4);
  mailbox #(logic [W-1:0]) mb = new();
  if (1) begin : g
    semaphore sm = new(2);
  end
endmodule

module peer;
  int seen;
  initial begin
    #1 be_sv_hierarchical_mailbox_semaphore.box.get(seen);
  end
endmodule

module be_sv_hierarchical_mailbox_semaphore;
  child #(.W(12)) u();
  peer p();
  mailbox #(int) box = new();
  logic [11:0] v;
  int keys, n;
  initial begin
    u.mb.put(12'habc);
    u.mb.get(v);
    keys = u.g.sm.try_get(2);
    n = u.mb.num();
    u.g.sm.put(2);
    box.put(77);
    #2;
    if (v == 12'habc && keys == 1 && n == 0 && p.seen == 77) $display("PASS");
    else $display("FAIL v=%h keys=%0d n=%0d seen=%0d", v, keys, n, p.seen);
    $finish;
  end
endmodule


// ==== sv_hierarchical_calls ====
// IEEE 1800-2017 23.8: functions and tasks of other module instances and of
// generate blocks called through hierarchical names, reading and writing
// the variables of the instance that declares them.
module counter;
  int count = 0;
  function automatic int scaled(input int factor);
    return count * factor;
  endfunction
  task automatic bump(input int by);
    count += by;
  endtask
endmodule

module sv_hierarchical_calls;
  counter u();
  if (1) begin : blk
    function automatic int twice(input int value);
      return value * 2;
    endfunction
  end

  initial begin
    static int failures = 0;
    u.bump(3);
    u.bump(4);
    if (u.count != 7) failures++;
    if (u.scaled(2) != 14) failures++;
    if (blk.twice(5) != 10) failures++;
    if (sv_hierarchical_calls.u.scaled(1) != 7) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule


// ==== sv_hierarchical_real_generate_element ====
// IEEE 1800-2023 23.6, 27.4, 23.3.3.5: a hierarchical name through an
// element of a loop generate or of an instance array (`g[1].c.r`,
// `arr[0].r`) denotes the real variable of that element: read, assigned and
// used in real arithmetic as a real, like `a.r` or a name through an
// unindexed generate block.
module sv_hierarchical_real_generate_element_leaf #(parameter int QUARTERS = 0);
  real r;
  initial r = QUARTERS / 4.0;
endmodule

module sv_hierarchical_real_generate_element;
  sv_hierarchical_real_generate_element_leaf #(.QUARTERS(5)) a ();
  for (genvar i = 0; i < 2; i++) begin : g
    sv_hierarchical_real_generate_element_leaf #(.QUARTERS(10 + 4 * i)) c ();
  end
  sv_hierarchical_real_generate_element_leaf #(.QUARTERS(3)) arr [1:0] ();
  real copy, sum;
  initial begin
    #1;
    copy = g[1].c.r;
    sum = g[0].c.r + a.r + arr[0].r;
    if (copy == 3.5 && sum == 4.5 && g[0].c.r * 2.0 == 5.0)
      $display("PASS");
    else
      $display("FAIL copy=%f sum=%f g0=%f arr0=%f", copy, sum, g[0].c.r,
        arr[0].r);
  end
endmodule


// ==== bf_r5_sv_initial_replay_20261208 ====
// IEEE 1800-2017 6.8, 9.2.1, 27.4: every instance of a generate loop sets
// its variables' declaration initial values and runs its initial
// procedures with its own parameter values and its own variables (each
// instance replays one lowered body: REPLAN R5 S7). Instances with equal
// parameters, instances with different ones, a named initial block and an
// unnamed one, and an initializer that reads a parameter. Expected values
// from Vivado xsim 2025.2.1.
module leaf_c1 #(parameter int K = 1) (input logic clk);
  logic [7:0] q = 8'd3;
  logic [7:0] w = 8'(K * 5);
  logic [15:0] r;
  int s;
  initial begin : setup
    r = 16'(K * 100);
  end
  initial s = K + 7;
  always @(posedge clk) q <= q + 8'(K);
endmodule

module top_c2;
  logic clk = 0;
  for (genvar i = 0; i < 4; i++) begin : g
    leaf_c1 #(.K(i < 2 ? 2 : i)) l(clk);
  end
  initial begin
    #1;
    if (g[0].l.q != 3 || g[3].l.q != 3 || g[1].l.w != 10 || g[3].l.w != 15
        || g[0].l.r != 200 || g[1].l.r != 200 || g[2].l.r != 200
        || g[3].l.r != 300 || g[0].l.s != 9 || g[3].l.s != 10)
      $display("FAIL init %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d",
        g[0].l.q, g[3].l.q, g[1].l.w, g[3].l.w, g[0].l.r, g[1].l.r,
        g[2].l.r, g[3].l.r, g[0].l.s, g[3].l.s);
    repeat (2) begin
      #5 clk = 1;
      #5 clk = 0;
    end
    if (g[0].l.q != 7 || g[1].l.q != 7 || g[2].l.q != 7 || g[3].l.q != 9)
      $display("FAIL q %0d %0d %0d %0d", g[0].l.q, g[1].l.q, g[2].l.q,
        g[3].l.q);
    else
      $display("PASS");
    $finish;
  end
endmodule


// ==== be_sv_interface_port_task_shadowed_static ====
// IEEE 1800-2023 13.3.2, 23.9, 25.3: a static task of an interface keeps its
// static variables in the interface instance; a call through an interface
// port runs in the instance connected to it. Inside tsk the local `count`
// hides the interface's `count` (lexical scope first, 23.9), so a call
// increments ifc_N.tsk.count and leaves ifc_N.count alone; each port reaches
// only its own connected instance. u0 calls through its port twice, u1 three
// times: a.tsk.count == 2, b.tsk.count == 3, a.count == 100, b.count == 200,
// and each call returns its instance's tsk.count + count * 1000.
// (Vivado xsim 2025.2.1 prints PASS.)
interface shadow_if;
  int count;
  task tsk(output int r);
    static int count = 0;
    count = count + 1;
    r = count + shadow_if.count * 1000;
  endtask
endinterface

module shadow_user #(parameter int N = 1) (shadow_if p);
  int last;
  initial begin
    #1;
    repeat (N) p.tsk(last);
  end
endmodule

module be_sv_interface_port_task_shadowed_static;
  shadow_if a();
  shadow_if b();
  shadow_user #(.N(2)) u0(.p(a));
  shadow_user #(.N(3)) u1(.p(b));
  int failures;
  initial begin
    a.count = 100;
    b.count = 200;
    #2;
    if (a.tsk.count !== 2) failures++;
    if (b.tsk.count !== 3) failures++;
    if (a.count !== 100 || b.count !== 200) failures++;
    if (u0.last !== 100002 || u1.last !== 200003) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d: %0d %0d %0d %0d %0d %0d", failures, a.tsk.count,
                  b.tsk.count, a.count, b.count, u0.last, u1.last);
  end
endmodule


// ==== be_sv_interface_port_task_specialization ====
// IEEE 1800-2023 25.3, 25.7: a task called through an interface port runs in
// the interface instance connected to it, with that instance's parameters:
// ifc is pif #(.W(16)), so the formal d of tsk is 16 bits wide even though
// the module that calls it sees only the port, and W defaults to 8.
// seen == $bits(d) * 1000 + W == 16016. (Vivado xsim 2025.2.1 prints PASS.)
interface pif #(parameter int W = 8);
  int seen;
  task tsk(input logic [W-1:0] d);
    seen = $bits(d) * 1000 + W;
  endtask
endinterface

module user(pif ifc);
  initial begin
    #1 ifc.tsk('0);
  end
endmodule

module be_sv_interface_port_task_specialization;
  pif #(.W(16)) ifc();
  user uut(.ifc);
  initial begin
    #2;
    if (ifc.seen == 16016) $display("PASS");
    else $display("FAIL seen=%0d", ifc.seen);
    $finish;
  end
endmodule


// ==== bf_r5_sv_interface_port_replay_20261208 ====
// IEEE 1800-2017 25.3, 25.5, 9.2.2, 27.4: each instance of a generate loop
// reads, waits on and writes the members of the interface instance its
// interface port connects, never another instance's (each instance replays
// one lowered body: REPLAN R5 S7). Instances with equal parameters and with
// different ones; a modport port; an event control, a read and a
// nonblocking write through the port; an initial procedure reading through
// it; a port without a modport whose process also names one instance's
// interface by an absolute name (a member read and a function call, 23.6):
// those stay that instance's in every instance, while the same members
// through the port are each instance's own. Expected values from Vivado
// xsim 2025.2.1.
interface rp_if(input logic clk);
  logic [7:0] d;
  logic [7:0] q;
  logic [7:0] seen;
  logic [7:0] q2;
  logic [7:0] q3;
  logic [7:0] q4;
  function automatic logic [7:0] dval();
    return d;
  endfunction
  modport user(input clk, input d, output q, output seen);
endinterface

module rp_leaf #(parameter int K = 1) (rp_if.user b);
  initial b.seen = 8'(K + 40);
  always @(posedge b.clk) b.q <= b.d + 8'(K);
endmodule

module rp_abs (rp_if b);
  always @(posedge b.clk) b.q2 <= top_c3.g[0].bi.d;
endmodule

module rp_port_call (rp_if b);
  always @(posedge b.clk) b.q4 <= b.dval();
endmodule

module rp_abs_call (rp_if b);
  always @(posedge b.clk) b.q3 <= top_c3.g[0].bi.dval();
endmodule

module top_c3;
  logic clk = 0;
  for (genvar i = 0; i < 4; i++) begin : g
    rp_if bi(clk);
    rp_leaf #(.K(i < 2 ? 3 : i)) l(bi);
    rp_abs a(bi);
    rp_abs_call c(bi);
    rp_port_call pc(bi);
  end
  initial begin
    g[0].bi.d = 8'd10;
    g[1].bi.d = 8'd20;
    g[2].bi.d = 8'd30;
    g[3].bi.d = 8'd40;
    #1;
    if (g[0].bi.seen != 43 || g[1].bi.seen != 43 || g[2].bi.seen != 42
        || g[3].bi.seen != 43)
      $display("FAIL seen %0d %0d %0d %0d", g[0].bi.seen, g[1].bi.seen,
        g[2].bi.seen, g[3].bi.seen);
    #4 clk = 1;
    #5 clk = 0;
    if (g[0].bi.q != 13 || g[1].bi.q != 23 || g[2].bi.q != 32
        || g[3].bi.q != 43)
      $display("FAIL q %0d %0d %0d %0d", g[0].bi.q, g[1].bi.q, g[2].bi.q,
        g[3].bi.q);
    else if (g[1].bi.q2 != 10 || g[3].bi.q2 != 10 || g[1].bi.q3 != 10
        || g[3].bi.q3 != 10 || g[0].bi.q4 != 10 || g[1].bi.q4 != 20
        || g[3].bi.q4 != 40)
      $display("FAIL abs %0d %0d %0d %0d %0d %0d %0d", g[1].bi.q2,
        g[3].bi.q2, g[1].bi.q3, g[3].bi.q3, g[0].bi.q4, g[1].bi.q4,
        g[3].bi.q4);
    else
      $display("PASS");
    $finish;
  end
endmodule


// ==== sv_interface_packed_type_actuals_20261013 ====

interface channel_if #(parameter type T = logic [7:0]);
  T payload;
endinterface

interface width_pair_if #(
    parameter type A = logic,
    parameter type B = logic
);
  A first;
  B second;
  logic [3:0] ordinary;
endinterface

interface typed_member_width_if #(parameter type T = logic);
  T payload;
  wire [$bits(payload)-1:0] mirror;
  assign mirror = payload;
endinterface

interface typed_member_array_decl_width_if #(parameter type T = logic);
  T payload [1:0];
  localparam int PAYLOAD_BITS = $bits(payload);
endinterface

interface hierarchical_write_if #(parameter type T = logic [7:0]);
  T data;
  logic [$bits(data)-1:0] other_data;
endinterface

module hierarchical_interface_write_case #(parameter int W = 3);
  typedef struct packed { logic [W-1:0] field; } write_type_t;
  hierarchical_write_if #(.T(write_type_t)) the_intf();
  logic [W-1:0] signal;

  always_comb begin
    the_intf.data.field = signal;
    the_intf.other_data = signal;
  end

  initial begin
    signal = '1;
    #1;
    if (the_intf.data.field !== {W{1'b1}}
        || the_intf.other_data !== {W{1'b1}}) begin
      $fatal(1, "interface hierarchical assignment mismatch for W=%0d", W);
    end
  end
endmodule

interface width_derived_leaf_if #(parameter type T = logic);
  T payload;
endinterface

interface lexical_shadow_if;
  logic [2:0] field;
endinterface

module lexical_shadow_child(output logic [2:0] value);
  typedef struct packed { logic [2:0] field; } lexical_shadow_t;
  lexical_shadow_t ifc;

  always_comb begin
    ifc.field = 3'b101;
    value = ifc.field;
  end
endmodule

interface width_derived_parent_if #(parameter type T = logic);
  width_derived_leaf_if #(.T(logic [$bits(T)*2-1:0])) child();
endinterface

module width_type_leaf #(parameter type T = logic) (
  input T value_in,
  output T value_out
);
  assign value_out = value_in;
endmodule

module width_type_forwarder #(parameter type T = logic) (
  width_derived_leaf_if bus,
  output T value_out
);
  width_type_leaf #(.T(T)) leaf (
    .value_in(bus.payload),
    .value_out(value_out)
  );
endmodule

interface signed_type_if #(parameter type T = logic signed [7:0]);
  T payload;
endinterface

module signed_type_leaf #(parameter type T = logic signed [7:0]) (
  input T value_in,
  output T value_out
);
  assign value_out = value_in >>> 1;
endmodule

module signed_type_forwarder #(parameter type T = logic signed [7:0]) (
  signed_type_if bus,
  output T value_out
);
  signed_type_leaf #(.T(T)) leaf (
    .value_in(bus.payload),
    .value_out(value_out)
  );
endmodule

module width_case #(parameter int W = 3) ();
  typedef logic [W-1:0] word_t;
  typedef struct packed {
    logic [W-1:0] data;
    bit valid;
  } packet_t;
  typedef packet_t [1:0] packet_array_t;

  channel_if #(.T(word_t)) typedef_bus();
  channel_if #(.T(packet_t)) struct_bus();
  channel_if #(.T(packet_array_t)) struct_array_bus();
  channel_if #(.T(logic [W+1:0])) range_bus();
  width_pair_if #(
    .A(logic [W-1:0]),
    .B(logic [W+1:0])
  ) pair_bus();
  typed_member_width_if #(.T(word_t)) typed_member_word_bus();
  typed_member_width_if #(.T(packet_t)) typed_member_struct_bus();
  typed_member_width_if #(.T(packet_array_t)) typed_member_array_bus();
  typed_member_array_decl_width_if #(.T(word_t))
    typed_member_array_decl_bus();
  width_derived_parent_if #(.T(logic [W-1:0])) derived_bus();
  logic [2*W-1:0] forwarded_payload;
  width_type_forwarder #(.T(logic [2*W-1:0])) derived_forwarder (
    .bus(derived_bus.child),
    .value_out(forwarded_payload)
  );

  initial begin
    typedef_bus.payload = '1;
    struct_bus.payload = '1;
    struct_array_bus.payload = '1;
    range_bus.payload = '1;
    pair_bus.first = '1;
    pair_bus.second = '1;
    pair_bus.ordinary = '1;
    typed_member_word_bus.payload = '1;
    typed_member_struct_bus.payload = '1;
    typed_member_array_bus.payload = '1;
    typed_member_array_decl_bus.payload[0] = '1;
    typed_member_array_decl_bus.payload[1] = '0;
    derived_bus.child.payload = '1;
    #1;
    if ($bits(typedef_bus.payload) != W
        || $bits(struct_bus.payload) != W + 1
        || $bits(struct_array_bus.payload) != 2 * (W + 1)
        || $bits(range_bus.payload) != W + 2
        || $bits(pair_bus.first) != W
        || $bits(pair_bus.second) != W + 2
        || $bits(pair_bus.ordinary) != 4
        || $bits(typed_member_word_bus.payload) != W
        || $bits(typed_member_word_bus.mirror) != W
        || $bits(typed_member_struct_bus.payload) != W + 1
        || $bits(typed_member_struct_bus.mirror) != W + 1
        || $bits(typed_member_array_bus.payload) != 2 * (W + 1)
        || $bits(typed_member_array_bus.mirror) != 2 * (W + 1)
        || typed_member_array_decl_bus.PAYLOAD_BITS != 2 * W
        || typed_member_array_decl_bus.payload[0] !== {W{1'b1}}
        || typed_member_array_decl_bus.payload[1] !== {W{1'b0}}
        || $bits(derived_bus.child.payload) != 2 * W
        || $bits(forwarded_payload) != 2 * W
        || pair_bus.first !== {W{1'b1}}
        || pair_bus.second !== {W+2{1'b1}}
        || pair_bus.ordinary !== 4'b1111
        || typed_member_word_bus.payload !== {W{1'b1}}
        || typed_member_word_bus.mirror !== {W{1'b1}}
        || typed_member_struct_bus.payload !== {W+1{1'b1}}
        || typed_member_struct_bus.mirror !== {W+1{1'b1}}
        || typed_member_array_bus.payload !== {2*(W+1){1'b1}}
        || typed_member_array_bus.mirror !== {2*(W+1){1'b1}}
        || derived_bus.child.payload !== {2*W{1'b1}}
        || forwarded_payload !== {2*W{1'b1}}
        || typedef_bus.payload !== {W{1'b1}}
        || struct_bus.payload !== {W+1{1'b1}}
        || struct_array_bus.payload !== {2*(W+1){1'b1}}
        || range_bus.payload !== {W+2{1'b1}}) begin
      $fatal(1, "packed type actual width mismatch for W=%0d", W);
    end
  end
endmodule

module top_c4;
  width_case #(.W(3)) narrow();
  width_case #(.W(7)) wide();
  hierarchical_interface_write_case #(.W(3)) write_narrow();
  hierarchical_interface_write_case #(.W(7)) write_wide();
  lexical_shadow_if ifc();
  logic [2:0] shadow_value;
  lexical_shadow_child lexical_shadow_dut(.value(shadow_value));
  signed_type_if #(.T(logic signed [3:0])) signed_logic_bus();
  signed_type_if #(.T(bit signed [3:0])) signed_bit_bus();
  logic signed [3:0] signed_logic_out;
  bit signed [3:0] signed_bit_out;
  signed_type_forwarder #(.T(logic signed [3:0])) signed_logic_dut (
    .bus(signed_logic_bus),
    .value_out(signed_logic_out)
  );
  signed_type_forwarder #(.T(bit signed [3:0])) signed_bit_dut (
    .bus(signed_bit_bus),
    .value_out(signed_bit_out)
  );

  initial begin
    ifc.field = 3'b000;
    signed_logic_bus.payload = 4'bx000;
    signed_bit_bus.payload = 4'bx000;
    #1;
    if (shadow_value !== 3'b101 || ifc.field !== 3'b000) begin
      $fatal(1, "lexical signal did not shadow enclosing interface handle");
    end
    if (signed_logic_out !== 4'bxx00
        || signed_bit_out !== 4'b0000
        || $isunknown(signed_bit_out)) begin
      $fatal(1, "signed type actual forwarding mismatch");
    end
    #1;
    $display("PASS");
    $finish;
  end
endmodule


// ==== m45_sv_nested_block_sformatf_string ====
// IEEE 1800-2023 21.3.3, 6.16, 9.3.1: $sformatf formats a string variable
// with %s wherever the variable is visible, here one declared in an
// enclosing begin-end block and named in a nested block and in a foreach
// body block (F-K-SV46: it was rejected as FSIM-ELAB-SVSTRING-019 when named
// in a block nested inside its own). Values verified on Vivado xsim 2025.2.1.
module top_c5;
  int failures;
  string seen;
  int names[string];
  initial begin
    begin
      automatic string s = "x";
      begin seen = $sformatf("n%s ", s); end
      begin begin seen = {seen, $sformatf("[%s]", s)}; end end
    end
    if (seen != "nx [x]") failures++;
    names["p"] = 1; names["r"] = 2;
    seen = "";
    foreach (names[k]) begin seen = {seen, $sformatf("%s=%0d ", k, names[k])}; end
    if (seen != "p=1 r=2 ") failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d seen '%s'", failures, seen);
  end
endmodule


// ==== sv_nested_default_packed_members_20261127 ====
// IEEE 1800-2023 10.9.2, 10.9.1, 6.11.1: a `default:` value applies to each
// member or element not otherwise set; a member or element of a packed
// structure type, which is no simple bit vector type and not the type of
// the value, takes it member by member. In '{default: 2} both members of
// the packed structure in_t (a, b) become 2, in an unpacked structure
// member (u.i) and in the elements of an unpacked array (ar), by an
// assignment and by a declaration's initializer. Values verified on
// Vivado xsim 2025.2.1.
module sv_nested_default_packed_members_20261127;
  typedef struct packed { logic [1:0] a; logic [3:0] b; } in_t;
  typedef struct { in_t i; logic [4:0] c; } uo_t;
  typedef in_t arr_t [2];
  uo_t u;
  arr_t ar;
  uo_t ui = '{default: 2};
  arr_t ari = '{default: 2};
  initial begin
    u = '{default: 2};
    ar = '{default: 2};
    #1;
    if (u.i.a === 2'd2 && u.i.b === 4'd2 && u.c === 5'd2
        && ar[0].a === 2'd2 && ar[0].b === 4'd2
        && ar[1].a === 2'd2 && ar[1].b === 4'd2
        && ui.i.a === 2'd2 && ui.i.b === 4'd2 && ui.c === 5'd2
        && ari[0].a === 2'd2 && ari[0].b === 4'd2
        && ari[1].a === 2'd2 && ari[1].b === 4'd2)
      $display("PASS");
    else
      $display("FAIL C %0d %0d %0d D %0d %0d %0d %0d Ci %0d %0d %0d Di %0d %0d %0d %0d",
        u.i.a, u.i.b, u.c, ar[0].a, ar[0].b, ar[1].a, ar[1].b,
        ui.i.a, ui.i.b, ui.c, ari[0].a, ari[0].b, ari[1].a, ari[1].b);
  end
endmodule


// ==== sv_nested_interface_member_port_20261013 ====

interface leaf_if #(parameter int WIDTH = 1);
  logic [WIDTH-1:0] payload;
endinterface

interface wrapper_if;
  leaf_if #(3) nested();
endinterface

module leaf_consumer #(parameter int WIDTH = 3)(leaf_if bus);
  initial begin
    #1;
    bus.payload = {WIDTH{1'b1}};
  end
endmodule

module wrapper_consumer(wrapper_if bus);
  leaf_consumer #(.WIDTH(3)) nested_sink(.bus(bus.nested));
endmodule

module top_c6;
  wrapper_if outer();
  wrapper_if \escaped.outer ();
  wrapper_consumer sink(.bus(outer));
  leaf_consumer #(.WIDTH(3)) escaped_sink(
      .bus(\escaped.outer .nested));

  initial begin
    #2;
    if ($bits(outer.nested.payload) != 3
        || outer.nested.payload !== 3'b111
        || $bits(\escaped.outer .nested.payload) != 3
        || \escaped.outer .nested.payload !== 3'b111) begin
      $fatal(1, "nested interface port lost its member path");
    end
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_nonblocking_struct_members ====
// IEEE 1800-2017 10.4.2: nonblocking assignments to members of unpacked
// structures and of unpacked arrays of structures update the members in the
// NBA region, and several such writes in one time step all take effect.
module sv_nonblocking_struct_members;
  typedef struct {
    int foo;
    int bar;
  } entry_t;
  struct {
    logic x;
    logic [3:0] y;
  } flags;
  entry_t table_q [2];
  int failures = 0;

  initial begin
    flags.x = 0;
    flags.y = 4'h1;
    table_q[0].foo = 5;
    table_q[0].bar = 6;
    table_q[1].foo = 7;
    flags.x <= 1;
    flags.y <= 4'h9;
    table_q[0].foo <= 0;
    table_q[0].bar <= 8;
    table_q[1].foo <= table_q[0].foo;
    if (flags.x !== 1'b0 || table_q[0].foo != 5) failures++;
    #1;
    if (flags.x !== 1'b1 || flags.y !== 4'h9) failures++;
    if (table_q[0].foo != 0 || table_q[0].bar != 8) failures++;
    if (table_q[1].foo != 5) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_package_class_handle_initializers ====
// IEEE 1800-2023 6.21, 8.7: package variables initialized by `new` run their
// constructors in declaration order with the package's other initializers.
package log_pkg;
  int order[$];
  string names[$];
endpackage
package p;
  int base = 5;
  class C;
    int v;
    string n;
    static int made = 0;
    function new(int a, string s);
      v = a + base;
      n = s;
      made++;
      log_pkg::order.push_back(v);
      log_pkg::names.push_back(s);
    endfunction
  endclass
  class B #(int K = 1);
    int k = K * 3;
  endclass
  C first = new(1, "first");
  int mid = first.v * 2;
  C second = new(mid, "second");
  B #(4) b4 = new;
  B b1 = new;
endpackage
module top_c7;
  initial begin
    if (p::first.v == 6 && p::mid == 12 && p::second.v == 17
        && p::C::made == 2 && p::b4.k == 12 && p::b1.k == 3
        && log_pkg::order.size() == 2 && log_pkg::order[1] == 17
        && log_pkg::names[0] == "first")
      $display("PASS");
    else
      $display("FAIL %0d %0d %0d %0d %0d %0d %p", p::first.v, p::mid,
        p::second.v, p::C::made, p::b4.k, p::b1.k, log_pkg::order);
  end
endmodule


// ==== sv_package_generate_scope_writes ====
// IEEE 1800-2023 26.3 and 27.4: processes in loop generate scopes write
// package variables through the package scope: a counter, an unpacked array
// element, a queue, a string and an associative array.
package q;
  int passed = 0;
  int arr[4];
  int dq[$];
  string s = "";
  int assoc[string];
endpackage

module top_c8;
  for (genvar i = 0; i < 3; i++) begin : g
    initial begin
      #(i + 1);
      q::passed++;
      q::arr[i] = i * 10 + 1;
      q::dq.push_back(i);
      q::s = {q::s, "x"};
      q::assoc[$sformatf("k%0d", i)] = i;
    end
  end
  initial begin
    #5;
    if (q::passed == 3 && q::arr[0] == 1 && q::arr[1] == 11
        && q::arr[2] == 21 && q::arr[3] == 0 && q::dq.size() == 3
        && q::dq[2] == 2 && q::s == "xxx" && q::assoc.num() == 3
        && q::assoc["k1"] == 1)
      $display("PASS");
    else
      $display("FAIL passed=%0d arr=%0d,%0d,%0d dq=%0d s=%s assoc=%0d",
        q::passed, q::arr[0], q::arr[1], q::arr[2], q::dq.size(), q::s,
        q::assoc.num());
  end
endmodule


// ==== be_sv_packed_struct_member_element ====
// IEEE 1800-2023 7.2.1, 7.4.1: a member of a packed structure that is itself
// a packed array of structures is selected by index, then by member:
// main.sub_list[1].sub_local is bits [63:32] of sub_list, bits [63:32] of
// main; main.sub_list[0].sub_local bits [31:0]. An element of a packed array
// of structures (pair[1].hi) is selected the same way. Reads and writes of
// each name reach its own bits only. (Vivado xsim 2025.2.1 prints PASS.)
module be_sv_packed_struct_member_element;
  typedef struct packed {
    logic [31:0] sub_local;
  } row_entry_t;
  typedef struct packed {
    logic [31:0] row_local;
    row_entry_t [1:0] sub_list;
  } row_t;
  typedef struct packed {
    logic [3:0] hi;
    logic [3:0] lo;
  } nib_t;
  row_t main;
  nib_t [1:0] pair;
  int failures;
  initial begin
    main = '0;
    main.row_local = 32'hCAFE;
    main.sub_list[0].sub_local = 32'h0ACE;
    main.sub_list[1].sub_local = 32'h0ECA;
    pair = '0;
    pair[1].hi = 4'h9;
    pair[0].lo = 4'h3;
    if (main.sub_list[1].sub_local !== 32'h0ECA) failures++;
    if (main.sub_list[0].sub_local !== 32'h0ACE) failures++;
    if (main !== 96'h0000cafe00000eca00000ace) failures++;
    if (pair[1].hi !== 4'h9 || pair[1].lo !== 4'h0) failures++;
    if (pair !== 16'h9003) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d main=%h pair=%h", failures, main, pair);
  end
endmodule


// ==== sv_pattern_files_and_production_defaults ====
// IEEE 1800-2017 21.2.1.7: `%p` written to a file shows an enumeration
// value by name; 18.17.7: a production formal's default value may contain
// commas inside a call.
module sv_pattern_files_and_production_defaults;
  typedef enum {RED, GREEN} color_t;
  color_t color = GREEN;
  int fd;
  int total;
  int failures;
  string line;

  function int add(int a, int b);
    return a + b;
  endfunction

  initial begin
    fd = $fopen("sv_pattern_files_and_production_defaults.txt", "w");
    $fwrite(fd, "%p\n", color);
    $fclose(fd);
    fd = $fopen("sv_pattern_files_and_production_defaults.txt", "r");
    void'($fgets(line, fd));
    $fclose(fd);
    if (line != "GREEN\n") failures++;
    randsequence (main)
      main : step(1) step();
      step (int x = add(2, 3)) : { total += x; };
    endsequence
    if (total != 6) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
