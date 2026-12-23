// fsim: top=sv_real_values_and_events top=top top=sv_sequence_properties top=sv_sformat_packed_output_batch58 top=sv_shared_function_containers top=sv_sscanf_hierarchy_batch58 top=sv_sscanf_packed_source_batch56 top=sv_sscanf_time_batch58 top=sv_sscanf_unknown_format_batch58 top=sv_two_state_container_writes top=sv_two_state_member_reads top=sv_two_state_results top=sv_static_callable_storage top=sv_static_interface_storage top=sv_stream_unpack_resize top=sv_stream_unpack_stream_source top=sv_streaming_builtin_slice_batch57 top=sv_streaming_unpack top=sv_string_containers top=sv_string_conversion_signed std=2017
// SPDX-License-Identifier: Apache-2.0
// Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== sv_real_values_and_events ====
// IEEE 1800-2017 6.12.2: integral and real values convert on assignment to
// container elements and function arguments; 11.3.1: a real operand makes an
// operation real, and 11.4.3: a real power; 11.4.13: compound assignments
// and increments of real variables and array elements; 9.4.2: an event
// control on a real array element; 10.4.2: a nonblocking assignment with an
// intra-assignment event control does not block its process; 10.6.2: a
// released variable keeps its forced value; 23.6: a hierarchical reference to
// an instance parameter; 13.4.5: a built-in method without parentheses;
// 21.2.3: $monitor arguments that are expressions.
module sv_real_values_and_events_child #(parameter int WIDTH = 4,
    parameter real SCALE = 0.5) ();
endmodule

module sv_real_values_and_events;
  real dyn[];
  shortreal single[];
  real fixed_array[2];
  real watched[2];
  real seen;
  integer i = 7;
  int iq[$];
  int failures = 0;
  time unset_time;
  int held;
  int delayed = 1;
  reg go = 0;

  sv_real_values_and_events_child #(.WIDTH(6), .SCALE(2.5)) child();

  function automatic real plus_three(input real x);
    plus_three = x + 3;
  endfunction

  function automatic int truncate(input int x);
    truncate = x;
  endfunction

  always @(watched[0]) seen = watched[0];

  task check_real(input real got, input real expected, input string what);
    if (got != expected) begin
      $display("FAIL %s: got %f expected %f", what, got, expected);
      failures++;
    end
  endtask

  task check(input int got, input int expected, input string what);
    if (got != expected) begin
      $display("FAIL %s: got %0d expected %0d", what, got, expected);
      failures++;
    end
  endtask

  initial begin
    real r;
    dyn = new[3];
    single = new[2];
    dyn[1] = i;
    single[0] = 5;
    fixed_array[1] = 3;
    check_real(dyn[1] + 1, 8.0, "integral to real element");
    check_real(single[0], 5.0, "integral to shortreal element");
    check_real(fixed_array[1], 3.0, "integral to fixed real element");
    fixed_array[0] = 8.0;
    fixed_array[0] += 1.0;
    fixed_array[0] *= 2.0;
    fixed_array[0]--;
    check_real(fixed_array[0], 17.0, "real element updates");
    r = 5;
    r++;
    r /= 4;
    check_real(r, 1.5, "real variable updates");
    check_real(plus_three(i), 10.0, "integral argument to real formal");
    check_real(plus_three(5), 8.0, "constant argument to real formal");
    check(truncate(2.6), 3, "real argument to integral formal");
    check_real(2.0 ** 3, 8.0, "real power");
    check_real(unset_time / 2.0, 0.0, "unknown time in a real operation");
    #10;
    check_real($time / 4.0, 2.5, "time divided by real");
    watched[0] = 1.25;
    #1;
    check_real(seen, 1.25, "event on a real array element");
    delayed <= @(posedge go) 2;
    check(delayed, 1, "nonblocking event assignment does not block");
    #1 go = 1;
    #1;
    check(delayed, 2, "nonblocking event assignment update");
    held = 1;
    force held = 4;
    release held;
    check(held, 4, "released variable keeps its forced value");
    check(child.WIDTH, 6, "hierarchical parameter reference");
    check_real(child.SCALE, 2.5, "hierarchical real parameter");
    iq.push_back(4);
    iq.push_back(9);
    check(iq.size, 2, "size without parentheses");
    check(iq.pop_back, 9, "pop_back without parentheses");
    $monitor("monitor %0d", i + 1);
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_runtime_format_and_stream_with_batch89 ====
// $sformat and $sformatf with a format known only at run time (IEEE
// 1800-2017 21.3.3), $value$plusargs with a run-time user string and its
// found result (21.6), and an unpacking stream whose dynamic array operand
// has a `with` range (11.4.14.4).
module top;
  string fmt, res, s, query;
  logic signed [7:0] v;
  bit [31:0] w;
  real r;
  int found, value;
  byte q[], out_data[];
  byte packet[$];
  int header, length, crc, out_header, out_length, out_crc;
  bit ok = 1;

  task check(input string got, input string want);
    if (got != want) begin
      $display("FAIL got '%s' want '%s'", got, want);
      ok = 0;
    end
  endtask

  initial begin
    fmt = "%0d"; v = -5;
    $sformat(res, fmt, v);
    check(res, "-5");
    fmt = "%h|%s|%5.2f";
    w = 32'hdead; s = "hey"; r = 2.5;
    check($sformatf(fmt, w, s, r), "0000dead|hey| 2.50");
    check($sformatf({"x=", "%b"}, 3'b101), "x=101");
    fmt = "%d";
    check($sformatf(fmt, 4'd7), " 7");
    fmt = "%e";
    check($sformatf(fmt, 3), "3.000000e+00");

    value = 9;
    query = "NOT_GIVEN_ANYWHERE=%d";
    found = $value$plusargs(query, value);
    if (found != 0 || value != 9) begin
      $display("FAIL plusargs %0d %0d", found, value);
      ok = 0;
    end

    header = 12; length = 3; crc = 42;
    q = new[3];
    q[0] = 8'h11; q[1] = 8'h22; q[2] = 8'h33;
    packet = {<< 8 {header, length, q, crc}};
    {<< 8 {out_header, out_length, out_data with [0 +: out_length],
        out_crc}} = packet;
    if (out_header != 12 || out_length != 3 || out_data.size() != 3
        || out_data[0] != 8'h11 || out_data[2] != 8'h33 || out_crc != 42)
    begin
      $display("FAIL stream %0d %0d %0d %0d", out_header, out_length,
        out_data.size(), out_crc);
      ok = 0;
    end

    if (ok) $display("PASS");
  end
endmodule


// ==== sv_sequence_properties ====
// IEEE 1800-2017 16.7-16.12: sequence properties with ranged delays,
// consecutive and goto repetition, `or`, `not`, named sequences and property
// instances with actuals, `|->` and `|=>`, with overlapping attempts; 16.14:
// pass and fail action blocks. xsim 2025.2 does not simulate most of these
// forms; the expected counts follow from the stimulus table, where the
// posedge at 10k + 5 samples row k - 1.
module sv_sequence_properties;
  bit clk = 0;
  always #5 clk = ~clk;
  logic a = 0, b = 0, c = 0;
  int cyc = 0;
  int f1 = 0, f2 = 0, f3 = 0, f4 = 0, f5 = 0, f6 = 0, c1 = 0, c2 = 0;
  logic [2:0] rows [0:15] = '{3'b100, 3'b010, 3'b001, 3'b100, 3'b000,
    3'b000, 3'b110, 3'b011, 3'b001, 3'b100, 3'b010, 3'b010, 3'b010,
    3'b001, 3'b000, 3'b000};
  always @(negedge clk) begin
    {a, b, c} = rows[cyc];
    cyc <= cyc + 1;
  end

  sequence s_bc;
    b ##1 c;
  endsequence

  property p_next(x, y);
    x |=> y;
  endproperty

  property p_clocked(x, y);
    @(posedge clk) x |-> ##1 y;
  endproperty

  assert property (@(posedge clk) a |-> ##[1:2] b) else f1++;
  assert property (@(posedge clk) a |=> s_bc) else f2++;
  assert property (@(posedge clk) a |-> b[->1] ##1 c) else f3++;
  assert property (@(posedge clk) not (b ##1 b ##1 b)) else f4++;
  assert property (@(posedge clk) p_next(b, c || b)) else f5++;
  assert property (p_clocked(a, b)) else f6++;
  cover property (@(posedge clk) a ##1 b[*2]) c1++;
  cover property (@(posedge clk) (a ##1 b) or (b ##1 c)) c2++;

  int failures = 0;
  task check(input int got, input int expected, input string what);
    if (got !== expected) begin
      $display("FAIL %s: got %0d expected %0d", what, got, expected);
      failures++;
    end
  endtask

  initial begin
    #160;
    check(f1, 1, "a |-> ##[1:2] b failures");
    check(f2, 2, "a |=> s_bc failures");
    check(f3, 1, "a |-> b[->1] ##1 c failures");
    check(f4, 1, "not (b ##1 b ##1 b) failures");
    check(f5, 0, "property instance failures");
    check(f6, 1, "clocked property instance failures");
    check(c1, 1, "a ##1 b[*2] matches");
    check(c2, 6, "(a ##1 b) or (b ##1 c) matches");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_sformat_packed_output_batch58 ====
// IEEE 1800-2017 21.2.1.2, 21.3.3, 21.3.4.3, and 11.10.
module sv_sformat_packed_output_batch58;
  typedef struct packed {
    int signed_value;
    int unsigned unsigned_value;
  } packed_values_t;

  packed_values_t packed_values;
  typedef logic [31:0] packed_word_t;
  int signed_value;
  int unsigned unsigned_value;
  logic [16*8-1:0] signed_text;
  logic [16*8-1:0] signed_member_text;
  logic [16*8-1:0] unsigned_text;
  logic [16*8-1:0] unsigned_member_text;
  string empty_text;

  logic [63:0] scan_text;
  string raw_text;
  packed_word_t input_bits;
  logic [31:0] output_bits;
  int matched;

  initial begin
    signed_value = -20;
    unsigned_value = 32'hfffffff6;
    packed_values.signed_value = signed_value;
    packed_values.unsigned_value = unsigned_value;

    // With no format literal, these integral arguments use default decimal
    // formatting and the automatically selected field width.
    $swrite(signed_text, signed_value);
    $swrite(signed_member_text, packed_values.signed_value);
    if (signed_text !== signed_member_text
        || signed_text[127:88] !== '0
        || signed_text[87:0] !== 88'h20202020202020202d3230)
      $fatal(1, "$swrite packed target and signed packed-member value");

    $swrite(unsigned_text, unsigned_value);
    $swrite(unsigned_member_text, packed_values.unsigned_value);
    if (unsigned_text !== unsigned_member_text
        || unsigned_text[127:80] !== '0
        || unsigned_text[79:0] !== 80'h34323934393637323836)
      $fatal(1, "$swrite packed target and unsigned packed-member value");

    // A one-byte string literal occupies one 32-bit %u output word. The
    // runtime unit test checks its exact native-endian byte stream; this
    // round trip independently checks the value and four-byte length.
    $sformat(raw_text, "%u", "A");
    if (raw_text.len() != 4)
      $fatal(1, "$sformat string literal occupies a complete word");
    matched = $sscanf(raw_text, "%u", output_bits);
    if (matched != 1 || output_bits !== 32'h41)
      $fatal(1, "$sformat packed string-literal round trip");

    // No value arguments produce an empty string.
    $swrite(empty_text);
    if (empty_text.len() != 0)
      $fatal(1, "$swrite without values produces empty output");

    // $sformat assigns its generated string to an integral variable using
    // the string-literal rules; %u zeroes X/Z, while %z retains four-state
    // aval/bval bytes. The chosen bytes avoid embedded NUL characters.
    input_bits = 32'b000x100z_001z000x_101xxxzz_100z111x;
    $sformat(scan_text, "%u", input_bits);
    if (scan_text[63:32] !== '0)
      $fatal(1, "sformat 2-value output padding");
    matched = $sscanf(scan_text, "%u", output_bits);
    if (matched != 1
        || output_bits !== 32'b00001000_00100000_10100000_10001110)
      $fatal(1, "sscanf 2-value result clears X/Z");

    $sformat(raw_text, "%u", input_bits);
    if (raw_text.len() != 4)
      $fatal(1, "$sformat %u also accepts a string destination");
    matched = $sscanf(raw_text, "%u", output_bits);
    if (matched != 1
        || output_bits !== 32'b00001000_00100000_10100000_10001110)
      $fatal(1, "$sformat %u string destination round trip");

    $sformat(scan_text, "%z", input_bits);
    matched = $sscanf(scan_text, "%z", output_bits);
    if (matched != 1 || output_bits !== input_bits)
      $fatal(1, "sscanf 4-value result preserves the packed value");

    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_shared_function_containers ====
// A package class's static function reads its static queue, dynamic array,
// associative array and fixed array: every element, as they are now (IEEE
// 1800-2017 7.5, 7.8, 7.10, 8.9).
package sv_shared_function_containers_pkg;
  class registry;
    int id;
    static registry list[$];
    static registry slots[];
    static registry by_id[int];
    static registry fixed[4];
    static string names[$];
    function new(int i);
      id = i;
      list.push_back(this);
      by_id[i] = this;
      fixed[i - 3] = this;
      names.push_back($sformatf("n%0d", i));
    endfunction
    static function int queued();
      int result;
      for (int i = 0; i < list.size(); i++) result = 10 * result + list[i].id;
      return result;
    endfunction
    static function int second(); return list[1].id; endfunction
    static function bit present(); return list[1] != null; endfunction
    static function int dynamic_total();
      int result;
      foreach (slots[i]) result = 10 * result + slots[i].id;
      return result;
    endfunction
    static function int keyed(int key); return by_id[key].id; endfunction
    static function int fixed_total();
      int result;
      foreach (fixed[i]) if (fixed[i] != null) result = 10 * result + fixed[i].id;
      return result;
    endfunction
    static function string joined();
      string result;
      foreach (names[i]) result = {result, names[i]};
      return result;
    endfunction
  endclass
endpackage

module sv_shared_function_containers;
  import sv_shared_function_containers_pkg::*;
  int failures;
  function automatic void check(string what, int got, int expected);
    if (got != expected) begin
      $display("%s: got %0d, expected %0d", what, got, expected);
      failures++;
    end
  endfunction
  initial begin
    automatic registry a = new(3), b = new(4), c;
    registry::slots = new[2];
    registry::slots[0] = b;
    registry::slots[1] = a;
    check("queue", registry::queued(), 34);
    check("second", registry::second(), 4);
    check("present", registry::present(), 1);
    check("dynamic", registry::dynamic_total(), 43);
    check("associative", registry::keyed(4), 4);
    check("fixed", registry::fixed_total(), 34);
    check("strings", registry::joined() == "n3n4", 1);
    c = new(5);
    registry::list[1] = a;
    registry::slots[0] = c;
    check("queue again", registry::queued(), 335);
    check("second again", registry::second(), 3);
    check("dynamic again", registry::dynamic_total(), 53);
    check("associative again", registry::keyed(5), 5);
    check("fixed again", registry::fixed_total(), 345);
    check("strings again", registry::joined() == "n3n4n5", 1);
    if (failures == 0) $display("PASS");
    else $fatal(1, "%0d failures", failures);
  end
endmodule


// ==== sv_sscanf_hierarchy_batch58 ====
// IEEE 1800-2017 21.3.4.3, Table 21-8: %m returns the current path and reads no source data.
module sv_sscanf_hierarchy_batch58;
  logic [8*64-1:0] packed_path;
  string string_path;
  string task_path;
  int matched, value, task_matched;

  task automatic capture_task_path(output string observed_path,
                                   output int scan_result);
    scan_result = $sscanf("Z", "%mZ", observed_path);
  endtask

  initial begin : named_scope
    matched = $sscanf("", "%m", packed_path);
    if (matched != 1
        || packed_path != "sv_sscanf_hierarchy_batch58.named_scope")
      $fatal(1, "packed %m path or empty-source conversion");

    matched = $sscanf("N7", "%mN%d", string_path, value);
    if (matched != 2
        || string_path != "sv_sscanf_hierarchy_batch58.named_scope"
        || value != 7)
      $fatal(1, "string %m path or source consumption");

    capture_task_path(task_path, task_matched);
    if (task_matched != 1
        || task_path != "sv_sscanf_hierarchy_batch58.capture_task_path")
      $fatal(1, "subprogram %m path or literal after conversion");
    $display("PASS");
  end
endmodule


// ==== sv_sscanf_packed_source_batch56 ====
// IEEE 1800-2017 21.3.4.3: sscanf accepts a packed string source.
module sv_sscanf_packed_source_batch56;
  logic [8*64-1:0] source_text;
  logic [31:0] hex_value;
  int integer_value, matched, calls;
  real real_value;
  function automatic logic [63:0] next_text();
    calls++;
    return "42";
  endfunction
  initial begin
    source_text = "2a -17 1e1";
    matched = $sscanf(source_text, "%h %d %f", hex_value, integer_value, real_value);
    if (matched != 3 || hex_value != 'h2a || integer_value != -17 || real_value != 10.0)
      $fatal(1, "packed string fields");
    matched = $sscanf(next_text(), "%d", integer_value);
    if (matched != 1 || integer_value != 42 || calls != 1)
      $fatal(1, "packed source evaluated once");
    source_text = "12";
    matched = $sscanf(source_text, "%h", source_text);
    if (matched != 1 || source_text != 'h12)
      $fatal(1, "packed source snapshot before destination write");
    $display("PASS");
  end
endmodule


// ==== sv_sscanf_time_batch58 ====
// IEEE 1800-2017 21.3.4.3 and Table 21-8: %t parses a real field, then
// scales and rounds it using the active (or default) $timeformat profile.
module sv_sscanf_time_batch58;
  timeunit 1ns;
  timeprecision 10ps;

  real local_time;
  realtime realtime_time;
  shortreal short_time;
  integer matched;
  integer value;
  integer file_handle;

  initial begin
    // The default profile's unit is the global 10 ps precision, not this
    // module's 1 ns timeunit. One input unit therefore becomes 0.01 ns.
    matched = $sscanf("012345678925", "%t", local_time);
    if (matched != 1 || local_time != 123456789.25)
      $fatal(1, "default global-precision %t scaling");

    $timeformat(-3, 2, "ms", 10);
    matched = $sscanf("8.125", "%t", local_time);
    if (matched != 1 || local_time != 8130000.0)
      $fatal(1, "$timeformat unit scaling and precision rounding");

    $timeformat(-9, 3, "ns", 20);
    matched = $sscanf("-2.2566789 17", "%6t %d", local_time, value);
    if (matched != 2 || local_time != -2.256 || value != 6789)
      $fatal(1, "%t field width and following conversion");

    matched = $sscanf("+2.e+16789", "%6t %d", local_time, value);
    if (matched != 2 || local_time != 20.0 || value != 6789)
      $fatal(1, "%t exponent and following conversion");

    matched = $sscanf("123 1.0 5.125", "%d %*t %t", value, realtime_time);
    if (matched != 2 || value != 123 || realtime_time != 5.125)
      $fatal(1, "suppressed %t consumes without assignment");

    matched = $sscanf("3.125", "%t", short_time);
    if (matched != 1 || short_time != 3.125)
      $fatal(1, "shortreal %t target");

    file_handle = $fopen("sv_sscanf_time_batch58.txt", "w");
    if (file_handle == 0)
      $fatal(1, "%t file-scan witness could not open output");
    $fwrite(file_handle, "file 4.5 23");
    $fclose(file_handle);
    file_handle = $fopen("sv_sscanf_time_batch58.txt", "r");
    if (file_handle == 0)
      $fatal(1, "%t file-scan witness could not open input");
    matched = $fscanf(file_handle, "file %t %d", realtime_time, value);
    $fclose(file_handle);
    if (matched != 2 || realtime_time != 4.5 || value != 23)
      $fatal(1, "$fscanf %t uses the current time format");

    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_sscanf_unknown_format_batch58 ====
// IEEE 1800-2017 21.3.4.3: an unknown bit in a packed integral format
// causes $sscanf to return EOF without assigning a scan target.
module sv_sscanf_unknown_format_batch58;
  typedef reg [80*8:1] packed_text_t;
  reg [80*8:1] str;
  packed_text_t packed_alias;
  integer a;
  integer matched;

  initial begin
    str = "A";
    packed_alias = "A";
    a = 17;
    matched = $sscanf(str, 'bx, a);
    if (matched !== -1 || a !== 17)
      $fatal(1,
        "unknown x in integral format must return EOF without assignment");

    a = -23;
    matched = $sscanf(str, 'bz, a);
    if (matched !== -1 || a !== -23)
      $fatal(1,
        "unknown z in integral format must return EOF without assignment");

    a = 31;
    matched = $sscanf(packed_alias, 'bx, a);
    if (matched !== -1 || a !== 31)
      $fatal(1,
        "a typedef of packed integral source must retain EOF behavior");

    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_two_state_container_writes ====
// A four-state value stored in a two-state element of an unpacked array, queue, dynamic or
// associative array, structure or class property takes 0 for its x and z bits (IEEE 1800-2017
// 6.3.1, 6.22.2, 10.9).
module sv_two_state_container_writes;
  typedef struct { int a; logic [3:0] l; } pair_t;
  typedef struct packed { bit [7:0] a; logic [3:0] l; } packed_t;
  class holder;
    int a;
    int q[$];
  endclass
  logic [7:0] d = 8'b1x0z_0x11;  // reads 8'b1000_0011 = 131 where two-state
  logic [7:0] dq[$];
  int failures = 0;

  int q[$];
  int dyn[];
  int assoc[int];
  int named[string];
  bit [7:0] fixed[0:1];
  bit [7:0] grid[0:1][0:1];
  int nested[$][$];
  int later[0:1];
  pair_t pairs[$];
  pair_t one;
  packed_t packs[$];
  bit [7:0] bytes[$];
  holder h = new;

  function automatic void check(int actual, int expected, string what);
    if (actual !== expected) begin
      failures++;
      $display("FAIL %s: %0d, expected %0d", what, actual, expected);
    end
  endfunction
  function automatic int first(int values[$]);
    return values[0];
  endfunction

  initial begin
    dq.push_back(d);
    q.push_back(d);
    q.push_front(d);
    q.insert(1, d);
    check(q.sum(), 393, "push");
    q[0] = 0;
    q[0] = d;
    check(q[0], 131, "queue element");
    q[1] += d;
    check(q[1], 0, "compound");
    q = {d, 5};
    check(q[0], 131, "concatenation");
    q = '{d, 5};
    check(q[0], 131, "pattern");
    foreach (dq[i]) q.push_back(dq[i]);
    check(q[2], 131, "element of a four-state queue");
    void'($cast(q[0], d));
    check(q[0], 131, "cast");
    dyn = new[2];
    dyn[1] = d;
    check(dyn[1], 131, "dynamic array");
    dyn = '{2{d}};
    check(dyn[0] + dyn[1], 262, "replicated pattern");
    assoc[3] = d;
    check(assoc[3], 131, "associative array");
    assoc = '{3: d, default: d};
    check(assoc[3] + assoc[9], 262, "associative pattern");
    named["a"] = d;
    check(named["a"], 131, "string key");
    fixed[1] = d;
    check(fixed[1], 131, "fixed array");
    fixed = '{default: d};
    check(fixed[0], 131, "default pattern");
    fixed[0][6:3] = d[6:3];
    check(fixed[0], 8'b1000_0011, "part");
    for (int i = 4; i < 5; i++) fixed[1][i+:2] = d[6:5];
    check(fixed[1], 8'b1000_0011, "indexed part");
    grid[1][0] = d;
    check(grid[1][0], 131, "two dimensions");
    nested.push_back('{1});
    nested[0].push_back(d);
    nested[0][0] = d;
    check(nested[0][0] + nested[0][1], 262, "nested queue");
    one.a = d;
    pairs.push_back(one);
    pairs.push_back('{d, d});
    pairs[0].a = 0;
    pairs[0].a = d;
    check(pairs[0].a + pairs[1].a, 262, "structure member");
    if (pairs[1].l !== 4'b0x11) begin
      failures++;
      $display("FAIL four-state member %b", pairs[1].l);
    end
    packs.push_back('{d, d});
    if (packs[0] !== 12'b1000_0011_0x11) begin
      failures++;
      $display("FAIL packed pattern %b", packs[0]);
    end
    bytes.push_back(d);
    bytes[0][2] = d[2];
    bytes[0][7:4] = d[7:4];
    check(bytes[0], 131, "packed element parts");
    h.a = d;
    h.q.push_back(d);
    h.q[0] = d;
    check(h.a + h.q[0], 262, "class properties");
    check(first('{d}), 131, "argument");
    later[0] <= d;
    later[1] <= #2 d;
    #3;
    check(later[0] + later[1], 262, "nonblocking");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_two_state_member_reads ====
// A two-state member read out of a four-state packed structure converts x and z to 0 (IEEE 1800-2017
// 7.2.1, 6.3.1), whether the structure is a class property, a queue's element, a variable or a
// function's result; so does a character of a string made from a vector (6.16). An element of events
// that does not exist is a null event (7.4.5).
module sv_two_state_member_reads;
  typedef struct packed { bit [7:0] a; logic [3:0] l; } pair_t;
  class holder;
    pair_t p;
  endclass

  holder h = new;
  pair_t whole, queue[$];
  logic [11:0] unknown = 'x;
  logic [15:0] letters;
  string text;
  event first, events[$];
  int failures = 0;

  function automatic pair_t made();
    pair_t result;
    result = unknown;
    return result;
  endfunction
  function automatic void check(logic [31:0] actual, int expected, string what);
    if (actual !== expected) begin
      failures++;
      $display("FAIL %s: %b, expected %b", what, actual, expected);
    end
  endfunction

  initial begin
    h.p = unknown;
    check(h.p.a, 0, "member of a class property");
    check(h.p.a[7:4], 0, "part of a member of a class property");
    check({h.p.a, 2'b01}, 1, "concatenated member of a class property");
    whole = unknown;
    check(whole.a, 0, "member of a variable");
    queue.push_back(unknown);
    check(queue[0].a, 0, "member of a queue element");
    check(made().a, 0, "member of a function result");
    if (h.p.l !== 4'bx) begin
      failures++;
      $display("FAIL the four-state member is %b", h.p.l);
    end
    whole = unknown;
    whole.a += 1;
    check(whole.a, 1, "compound assignment of a member");
    letters = 16'b0100_00x1_0100_0010;  // "A" where two-state, "B"
    text = string'(letters);
    check(text.getc(0), "A", "character of a string");
    check(text.len(), 2, "length of a string");
    letters = {8'bxxxx_xxxx, "C"};
    text = string'(letters);
    check(text.len(), 1, "a character of unknown bits is dropped");
    events.push_back(first);
    check(events[0] == first, 1, "event element");
    check(events[1] == null, 1, "missing event element");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_two_state_results ====
module sv_signed_parameter #(parameter signed OFFSET = 1);
  int minus_one = -1;
  wire [139:0] wide = minus_one + OFFSET;
  wire below = minus_one + OFFSET < 0;
endmodule

// No two-state variable, function result or structure member ever holds x or z: an operation with a
// four-state operand, a division by zero and a select outside a vector give x, which converts to 0
// where the value is assigned or returned (IEEE 1800-2017 6.3.1, 11.4.3, 11.5.1, 13.4.1).
module sv_two_state_results;
  logic [7:0] d = 8'b1x0z_0x11;  // reads 8'b1000_0011 = 131 where two-state
  localparam int EIGHT = 8, MINUS_SIX = -6;
  sv_signed_parameter #(65'd0) kept();
  int failures = 0;

  class holder;
    typedef struct packed { bit [7:0] a; logic [3:0] l; } pair_t;
    pair_t p;
    bit [7:0] v;
    static logic [139:0] wide = 2;
    function bit [7:0] plain(logic [7:0] x);
      return x;
    endfunction
    static function bit [7:0] shared(logic [7:0] x);
      return x;
    endfunction
    virtual function bit [7:0] dynamic_one(logic [7:0] x);
      return x;
    endfunction
  endclass

  function automatic bit [7:0] returned(logic [7:0] x);
    return x;
  endfunction
  function automatic bit [7:0] through_local(logic [7:0] x);
    bit [7:0] copy;
    copy = x;
    return copy | x;
  endfunction
  function automatic void check(logic [31:0] actual, int expected, string what);
    if (actual !== expected) begin
      failures++;
      $display("FAIL %s: %b, expected %b", what, actual, expected);
    end
  endfunction

  bit [7:0] b, ones = 8'hff;
  int whole, zero = 0;
  logic [15:0] modulus = 300;
  holder h = new;

  initial begin
    b = 5;
    b = b ^ d;
    check(b, 8'b1000_0010, "xor");
    b = 5;
    b ^= d;
    check(b, 8'b1000_0010, "compound xor");
    b = 5;
    b |= d;
    check(b, 8'b1000_0111, "compound or");
    b = 8'h0f;
    b &= d;
    check(b, 8'b0000_0011, "compound and");
    b = 5;
    b += d;
    check(b, 0, "compound add");
    b = 5;
    b <<= d[6];
    check(b, 0, "compound shift");
    b = 5;
    b[3:0] ^= d[3:0];
    check(b, 8'b0000_0010, "part xor");
    b = 5;
    b[1] ^= d[6];
    check(b, 5, "bit xor");
    b = ones - d;
    check(b, 0, "subtraction");
    begin
      automatic bit [7:0] inner = 5;
      inner = inner ^ d;
      check(inner, 8'b1000_0010, "automatic variable");
    end
    whole = 5;
    whole ^= d;
    check(whole, 32'b1000_0010, "int xor");
    whole = 5;
    whole = whole / zero;
    check(whole, 0, "division by zero");
    whole = 5;
    whole %= zero;
    check(whole, 0, "modulus by zero");
    whole = 5;
    whole /= zero;
    check(whole, 0, "compound division by zero");
    whole = 5;
    whole += d;
    check(whole, 0, "int compound add");
    b = 200;
    b %= modulus;
    check(b, 200, "modulus by a wider operand");
    b = 200;
    b /= modulus;
    check(b, 0, "quotient by a wider operand");
    whole = 7;
    whole %= 64'h1_0000_0005;
    check(whole, 7, "modulus by a 64-bit operand");
    whole = zero ** -1;
    check(whole, 0, "negative power of zero");
    if ((5 / zero) !== 'x) begin
      failures++;
      $display("FAIL a quotient by zero is not x");
    end
    b = ones[d[2:0]];
    check(b, 0, "unknown index");
    for (int i = 8; i < 9; i++) b = ones[i];
    check(b, 0, "index outside the vector");
    check(returned(d), 131, "function result");
    check(through_local(d), 131, "function result of an operation");
    check(h.plain(d), 131, "method result");
    check(holder::shared(d), 131, "static method result");
    check(h.dynamic_one(d), 131, "virtual method result");
    h.p = '0;
    h.p.a = d;
    h.p.l = d[3:0];
    if (h.p !== 12'b1000_0011_0x11) begin
      failures++;
      $display("FAIL members of a class property %b", h.p);
    end
    h.p.a[7:4] = d[7:4];
    check(h.p.a, 131, "part of a member");
    h.v = 0;
    h.v[7:4] = d[7:4];
    h.v[b[0] +: 2] = d[5:4];
    check(h.v, 8'b1000_0000, "part of a property");
    h.v = 5;
    h.v ^= d;
    check(h.v, 8'b1000_0010, "property xor");
    // A property above 64 bits with a decimal initializer (8.9).
    if (holder::wide !== 140'd2) begin
      failures++;
      $display("FAIL a wide property's initial value is %b", holder::wide);
    end
    // An operand that is x keeps it inside a larger expression (11.4.3).
    if ((zero == 0 ? 5 / zero : 1) !== 'x || {5 % zero} !== 32'bx
        || {8'h0, 24'(5 / zero)} !== {8'h0, 24'bx}) begin
      failures++;
      $display("FAIL a nested quotient by zero is not x");
    end
    // The exponent keeps its own sign and width (11.4.3, table 11-21).
    if (8'd7 ** -1 !== 0 || 32'd2 ** 100'h1_0000_0000_0000_0000 !== 0) begin
      failures++;
      $display("FAIL the exponent took the sign or width of the base");
    end
    // A constant part of an unsigned expression is computed unsigned
    // (11.8.2): 8 + 4294967290 at 64 bits, not 2.
    b = 5;
    if ({32'd0, 32'd5} / (int'(EIGHT) + MINUS_SIX) !== 0
        || b * 64'd1 / (EIGHT + MINUS_SIX) !== 0) begin
      failures++;
      $display("FAIL a constant operand kept its sign in an unsigned expression");
    end
    // A parameter written signed keeps its sign for an unsigned override
    // (6.20.2).
    if (kept.wide !== '1 || kept.below !== 1) begin
      failures++;
      $display("FAIL an overridden signed parameter is unsigned: %b %b", kept.wide, kept.below);
    end
    // An x, z or ? of a case item is not a 0 for a two-state case
    // expression (12.5, 12.5.1).
    b = 8'b0000_1010;
    whole = 0;
    case (b)
      8'b0000_101x: whole = 1;
      8'b0000_1010: whole = 2;
    endcase
    check(whole, 2, "case item with an x");
    whole = 0;
    casez (b)
      8'b0000_1??1: whole = 1;
      8'b0000_1??0: whole = 2;
    endcase
    check(whole, 2, "casez item with a ?");
    whole = 0;
    casex (b)
      8'b0000_1xx1: whole = 1;
      8'b0000_1xx0: whole = 2;
    endcase
    check(whole, 2, "casex item with an x");
    // The case expression and its items take the widest width before they
    // are computed, unsigned unless all are signed (12.5, 11.8.2).
    b = 8'hf0;
    whole = 0;
    case (~b)
      8'h0f: whole = 1;
      16'hff0f: whole = 2;
    endcase
    check(whole, 2, "case expression narrower than an item");
    whole = 0;
    case (b + 8'h20)
      8'h10: whole = 1;
      9'h110: whole = 2;
    endcase
    check(whole, 2, "case expression with a carry");
    whole = 0;
    case (16'hff0f)
      8'h0f: whole = 1;
      ~b: whole = 2;
    endcase
    check(whole, 2, "case item narrower than the expression");
    whole = 0;
    case (ones[3:0])
      1: whole = 1;
      '1: whole = 2;
    endcase
    check(whole, 0, "case item '1 beside a 32-bit item");
    case (ones[3:0])
      4'd1: whole = 1;
      '1: whole = 2;
    endcase
    check(whole, 2, "case item '1");
    whole = 0;
    case ({b[7], 1'b0})
      {2'b01, b[4:3]}: whole = 1;
      4'b0010: whole = 2;
    endcase
    check(whole, 2, "case concatenation narrower than an item");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_static_callable_storage ====
// IEEE 1800-2017 6.21, 13.3: static locals belong to the instance,
// retain their values across callers, and have hierarchical names.
module static_storage_child;
  function int count();
    static int calls = 10;
    calls++;
    return calls;
  endfunction

  function automatic int automatic_count();
    int calls = 20;
    calls++;
    return calls;
  endfunction

  function automatic int retained_count();
    static int calls = 30;
    calls++;
    return calls;
  endfunction
  function bit [7:0] serial();
    serial++;
  endfunction
  typedef int queue_t[$];
  function automatic int queue_count();
    static int values[$] = '{7};
    values.push_back(1);
    return values.size();
  endfunction
  function string letters();
    letters = {letters, "x"};
  endfunction
  function queue_t history();
    history.push_back(1);
  endfunction
  function queue_t local_history();
    local_history.push_back(3);
  endfunction
  function bit [79:0] wide_count();
    static bit [79:0] value = 80'h1234_5678_9abc_def0_0000;
    value++;
    return value;
  endfunction
  function logic [71:0] four_state();
    static logic [71:0] value = 72'hx1_z2_3456_789a_bcde_f0;
    return value;
  endfunction
  task append(output string text, output queue_t items);
    text = {text, "a"};
    items.push_back(2);
  endtask

  int first, second, retained_first, retained_second;
  int queue_first, queue_second;
  queue_t local_first, local_second;
  initial begin
    first = count();
    retained_first = retained_count();
    queue_first = queue_count();
    local_first = local_history();
    local_second = local_history();
    if (local_first.size() != 1 || local_second.size() != 2
        || local_first[0] != 3 || local_second[1] != 3)
      $fatal(1, "lexical static queue function invocation and copy");
    if (wide_count() != 80'h1234_5678_9abc_def0_0001
        || wide_count() != 80'h1234_5678_9abc_def0_0002
        || four_state() !== 72'hx1_z2_3456_789a_bcde_f0)
      $fatal(1, "wide four-state static initializers");
  end
  initial begin
    #1;
    second = count();
    retained_second = retained_count();
    queue_second = queue_count();
  end
endmodule

module automatic default_automatic_storage;
  int total;
  initial begin : repeated
    repeat (2) begin : body
      int value = 3;
      total += value;
      value = 5;
    end
  end
endmodule

module sv_static_callable_storage;
  static_storage_child a();
  static_storage_child b();
  default_automatic_storage c();
  for (genvar index = 0; index < 2; index++) begin : lanes
    event trigger;
    int triggers;
    always @trigger triggers++;
    initial begin : worker
      static int value = index;
      #2;
      value++;
    end
  end
  task record();
    static int value = 4;
    value++;
  endtask
  task retained_output(output bit [7:0] value);
    value++;
  endtask
  task delayed(inout int value);
    #2;
    value++;
  endtask
  task automatic isolated(inout int value);
    #2;
    value++;
  endtask
  int shared_a = 10, shared_b = 20;
  int isolated_a = 10, isolated_b = 20;
  bit [7:0] output_first, output_second;
  string letters_first, letters_second;
  int history_first[$], history_second[$];
  string output_text;
  int output_items[$];
  initial delayed(shared_a);
  initial begin #1; delayed(shared_b); end
  initial isolated(isolated_a);
  initial begin #1; isolated(isolated_b); end
  initial begin : named
    static int value = 6;
    #2;
    if (value != 9) $fatal(1, "named block storage");
  end
  int retained_loop_total;
  initial begin : repeated
    repeat (2) begin : body
      static int value = 2;
      retained_loop_total += value;
      value = 9;
    end
  end
  int initialization_count;
  function automatic int seed();
    initialization_count++;
    return 5;
  endfunction
  function int explicit_automatic();
    automatic int value = seed();
    return value++;
  endfunction
  function automatic int separate_blocks();
    int total = 0;
    begin
      int value = 1;
      total += value;
    end
    begin
      int value = 2;
      total += value;
    end
    begin
      int value = 3;
      total += value;
    end
    return total;
  endfunction
  initial begin
    #1;
    named.value = 9;
    record.value = 7;
    record();
    if (record.value != 8) $fatal(1, "task hierarchical storage");
    retained_output(output_first);
    retained_output(output_second);
    if (output_first != 1 || output_second != 2)
      $fatal(1, "static output formal retains its value");
    #2;
    if (a.first != 11 || a.second != 12 || b.second != 12)
      $fatal(1, "static local shared between processes");
    if (a.retained_first != 31 || a.retained_second != 32)
      $fatal(1, "explicit static local of automatic function");
    a.count.calls = 50;
    if (b.count.calls != 12) $fatal(1, "instance isolation");
    if (a.automatic_count() != 21 || a.automatic_count() != 21)
      $fatal(1, "automatic local lifetime");
    if (a.count() != 51 || b.count() != 13)
      $fatal(1, "hierarchical calls use instance storage");
    #1;
    if (shared_a != 21 || shared_b != 22 || delayed.value != 22)
      $fatal(1, "overlapping calls share static formals");
    if (isolated_a != 11 || isolated_b != 21)
      $fatal(1, "overlapping automatic calls keep separate formals");
    if (lanes[0].worker.value != 1 || lanes[1].worker.value != 2)
      $fatal(1, "generated static block storage");
    if (retained_loop_total != 11)
      $fatal(1, "static initializer runs once across block entries");
    if (explicit_automatic() != 5 || explicit_automatic() != 5
        || initialization_count != 2)
      $fatal(1, "automatic initializer runs once per call");
    if (a.serial() != 1 || a.serial() != 2 || b.serial() != 1)
      $fatal(1, "static function result storage");
    if (a.queue_first != 2 || a.queue_second != 3 || b.queue_second != 3
        || a.queue_count() != 4 || a.queue_count() != 5 || b.queue_count() != 4)
      $fatal(1, "static queue shared across call sites and processes");
    letters_first = a.letters();
    letters_second = a.letters();
    history_first = a.history();
    history_second = a.history();
    if (letters_first != "x" || letters_second != "xx" || b.letters() != "x"
        || history_first.size() != 1 || history_second.size() != 2)
      $fatal(1, "static string and queue function results");
    a.append(output_text, output_items);
    a.append(output_text, output_items);
    if (output_text != "aa" || output_items.size() != 2
        || a.append.text != "aa" || a.append.items.size() != 2)
      $fatal(1, "static string and queue output formals");
    if (separate_blocks() != 6)
      $fatal(1, "automatic locals in separate unnamed blocks");
    if (c.total != 6)
      $fatal(1, "module default automatic lifetime");
    ->lanes[0].trigger;
    ->lanes[1].trigger;
    #1;
    if (lanes[0].triggers != 1 || lanes[1].triggers != 1)
      $fatal(1, "indexed hierarchical event trigger");
    $display("PASS");
  end
endmodule


// ==== sv_static_interface_storage ====
// IEEE 1800-2017 6.21, 13.3, 25.9: static function results belong to
// the interface instance selected by a virtual interface handle.
interface static_result_bus;
  typedef int queue_t[$];
  function string letters();
    letters = {letters, "x"};
  endfunction
  function queue_t history();
    history.push_back(7);
  endfunction
endinterface

module sv_static_interface_storage;
  static_result_bus a();
  static_result_bus b();
  virtual static_result_bus handle;
  string first, second, other;
  int first_queue[$], second_queue[$], other_queue[$];
  initial begin
    handle = a;
    first = handle.letters();
    first_queue = handle.history();
    handle = b;
    other = handle.letters();
    other_queue = handle.history();
    handle = a;
    second = handle.letters();
    second_queue = handle.history();
    if (first != "x" || second != "xx" || other != "x"
        || first_queue.size() != 1 || second_queue.size() != 2
        || other_queue.size() != 1 || second_queue[1] != 7)
      $fatal(1, "virtual interface static result storage");
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_stream_unpack_resize ====
// IEEE 1800-2023 11.4.14.4: a variable-size array or queue as the target
// of a streaming concatenation is resized to take all the bits left after
// the fixed-size targets that follow it; a fixed-size target before it
// takes its bits first. Module and block variables, queues and dynamic
// arrays, either stream direction.
module sv_stream_unpack_resize;
  int failures;
  bit [3:0] m[$];
  int dm[];

  task automatic check(input string what, input bit ok);
    if (!ok) begin
      $display("FAIL %s", what);
      failures++;
    end
  endtask

  initial begin : main
    bit [3:0] n[$];
    int d[];
    byte b[$];
    bit [7:0] a;
    {>>{n}} = 16'hBEEF;
    check("queue of nibbles", n.size() == 4 && n[0] == 4'hB && n[3] == 4'hF);
    {>>{d}} = 64'h11112222_33334444;
    check("dynamic array of ints",
      d.size() == 2 && d[0] == 32'h11112222 && d[1] == 32'h33334444);
    {>>{m}} = 12'hABC;
    check("module queue", m.size() == 3 && m[2] == 4'hC);
    {>>{dm}} = 96'h1_00000002_00000003;
    check("module dynamic array", dm.size() == 3 && dm[2] == 3);
    {>>{a, b}} = 32'h01020304;
    check("fixed target first", a == 8'h01 && b.size() == 3 && b[2] == 8'h04);
    {<<8{b}} = 24'hAABBCC;
    check("byte reversal", b.size() == 3 && b[0] == 8'hCC && b[2] == 8'hAA);
    #1;
    {>>{d}} = 32'd5;
    check("after a wait", d.size() == 1 && d[0] == 5);
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_stream_unpack_stream_source ====
// IEEE 1800-2023 11.4.14.3, 11.4.14.4: the source of a streaming unpack may
// itself be a streaming concatenation of queues and arrays; its bit stream
// holds every operand's bits, however many elements they have, and a
// variable-size target takes all of them.
module sv_stream_unpack_stream_source;
  int failures;
  byte source[$];
  bit [3:0] head;

  task automatic check(input string what, input bit ok);
    if (!ok) begin
      $display("FAIL %s", what);
      failures++;
    end
  endtask

  initial begin : main
    bit [3:0] n[$];
    byte b[];
    shortint s[$];
    source = '{8'h12, 8'h34, 8'h56};
    {>>{n}} = {>>{source}};
    check("queue of nibbles", n.size() == 6 && n[0] == 4'h1 && n[5] == 4'h6);
    {>>{b}} = {<<8{source}};
    check("reversed bytes", b.size() == 3 && b[0] == 8'h56 && b[2] == 8'h12);
    {>>{head, n}} = {>>{source, 4'hF}};
    check("fixed target first", head == 4'h1 && n.size() == 6
      && n[0] == 4'h2 && n[5] == 4'hF);
    source.push_back(8'h78);
    {>>{s}} = {>>{source}};
    check("shortints", s.size() == 2 && s[0] == 16'h1234 && s[1] == 16'h5678);
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_streaming_builtin_slice_batch57 ====
module sv_streaming_builtin_slice_batch57;
  logic [63:0] word = 64'h0123456789abcdef;
  logic [63:0] value;
  logic [7:0] a, b;
  initial begin
    value = {<< byte {word}};
    if (value !== 64'hefcdab8967452301) $fatal(1, "byte slice");
    value = {<< shortint {word}};
    if (value !== 64'hcdef89ab45670123) $fatal(1, "shortint slice");
    value = {<< int {word}};
    if (value !== 64'h89abcdef01234567) $fatal(1, "int slice");
    value = {<< integer {word}};
    if (value !== 64'h89abcdef01234567) $fatal(1, "integer slice");
    value = {<< longint {word}};
    if (value !== word) $fatal(1, "longint slice");
    value = {<< time {word}};
    if (value !== word) $fatal(1, "time slice");
    value = {>> byte {word}};
    if (value !== word) $fatal(1, "rightward slice");
    {<< byte {a, b}} = 16'h1234;
    if (a !== 8'h34 || b !== 8'h12) $fatal(1, "target slice");
    value = {<< 8 {word}};
    if (value !== 64'hefcdab8967452301) $fatal(1, "constant slice");
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_streaming_unpack ====
// IEEE 1800-2017 11.4.14.3: a streaming concatenation as an assignment
// target unpacks the source into its operands.
module sv_streaming_unpack;
  logic [7:0] a, b;
  logic [3:0] n0, n1, n2, n3;
  logic [15:0] word;
  int failures = 0;

  initial begin
    {>>{a, b}} = 16'h1234;
    if (a !== 8'h12 || b !== 8'h34) begin
      $display("FAIL: left-to-right unpack a=%h b=%h", a, b);
      failures++;
    end
    {<<8{a, b}} = 16'h1234;
    if (a !== 8'h34 || b !== 8'h12) begin
      $display("FAIL: byte-reversed unpack a=%h b=%h", a, b);
      failures++;
    end
    word = 16'hABCD;
    {<<4{n0, n1, n2, n3}} = word;
    if ({n0, n1, n2, n3} !== 16'hDCBA) begin
      $display("FAIL: nibble-reversed unpack %h%h%h%h", n0, n1, n2, n3);
      failures++;
    end
    if (failures == 0)
      $display("PASS");
    $finish;
  end
endmodule


// ==== sv_string_containers ====
// IEEE 1800-2017 6.18: a typedef of a string-element unpacked container;
// 7.9.1: num() of an associative array is its number of entries.
module sv_string_containers;
  typedef string names_t[int];
  typedef int counts_t[string];
  names_t names;
  counts_t counts;

  initial begin
    static int failures = 0;
    names[3] = "three";
    names[7] = "seven";
    counts["a"] = 1;
    if (names.num() != 2 || names.size() != 2) failures++;
    if (names[7] != "seven") failures++;
    if (counts.num() != 1 || !counts.exists("a")) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule


// ==== sv_string_conversion_signed ====
// IEEE 1800-2023 6.16.8, 6.16.9, 11.8.1: str.atoi(), atohex(), atooct()
// and atobin() return an integer, and compare() and icompare() an int, so
// each is signed as an operand of an arithmetic, relational or shift
// expression and when it is extended into a wider context.
module sv_string_conversion_signed;
  int failures;
  string s;
  longint wide;

  task automatic check(input string what, input bit ok);
    if (!ok) begin
      $display("FAIL %s", what);
      failures++;
    end
  endtask

  initial begin
    s = "-12";
    check("atoi alone", s.atoi() == -12);
    check("atoi below zero", s.atoi() < 0);
    check("atoi plus two", s.atoi() + 2 == -10);
    check("atoi divided", s.atoi() / 4 == -3);
    check("atoi shifted", (s.atoi() >>> 1) == -6);
    wide = s.atoi();
    check("atoi widened", wide == -64'sd12);
    check("atoi in a wider sum", s.atoi() + 64'sd0 == -64'sd12);
    s = "ffffffff";
    check("atohex all ones", s.atohex() < 0);
    s = "37777777777";
    check("atooct all ones", s.atooct() == -1);
    s = "11111111111111111111111111111110";
    check("atobin minus two", s.atobin() + 1 == -1);
    s = "abc";
    check("compare plus zero", s.compare("abd") + 0 < 0);
    check("icompare widened", s.icompare("ABD") + 64'sd0 < 0);
    #1;
    s = "-7";
    check("after a wait", s.atoi() * 3 == -21);
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule
