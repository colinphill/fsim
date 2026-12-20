// fsim: top=sv_covergroup_report_options top=sv_covergroup_type_option_procedural top=sv_deferred_assertion_capture top=sv_deferred_assertion_disable_flush top=sv_deferred_assertion_display_actions top=sv_deferred_assertion_final_task top=sv_deferred_assertion_flush_task top=sv_deferred_assertion_flush_unrun_site top=sv_deferred_assertion_loop_keeps_reports top=sv_deferred_assertion_methods top=sv_deferred_assertion_started_action_runs top=sv_disable_called_task_activations top=top top=sv_display_unknown_time top=sv_event_iff_and_local_parameters top=sv_final_procedure_termination top=sv_force_switches_and_strengths top=top_c1 top=be_sv_generate_iteration_parameter_read top=be_sv_generate_shared_label_arms
// SPDX-License-Identifier: Apache-2.0
// Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== sv_covergroup_report_options ====
// IEEE 1800-2023 19.7 Table 19-1: option.comment, option.detect_overlap and
// option.cross_num_print_missing of a covergroup, coverpoint and cross are
// accepted and read back. detect_overlap set on bins that do not overlap
// raises no warning; cross_num_print_missing does not change coverage.
//   x covers 2 of its 3 bins: px coverage 2/3 = 66.67% (19.11.1), so
//   between 66 and 67.
module sv_covergroup_report_options;
  covergroup cg with function sample(input bit [2:0] x, input bit y);
    option.comment = "report group";
    px: coverpoint x {
      option.detect_overlap = 1;
      option.comment = "x values";
      bins low = {[0:1]};
      bins mid = {[2:3]};
      bins high = {[4:7]};
    }
    py: coverpoint y;
    xy: cross px, py {
      option.cross_num_print_missing = 2;
    }
  endgroup
  cg g = new;
  string group_comment, point_comment;
  int overlap, missing;
  real coverage;
  initial begin
    g.sample(0, 0);
    g.sample(2, 1);
    group_comment = g.option.comment;
    point_comment = g.px.option.comment;
    overlap = g.px.option.detect_overlap;
    missing = g.xy.option.cross_num_print_missing;
    coverage = g.px.get_inst_coverage();
    if (group_comment == "report group" && point_comment == "x values"
        && overlap == 1 && missing == 2 && coverage > 66.0 && coverage < 67.0)
      $display("PASS");
    else
      $display("FAIL comments=%s/%s overlap=%0d missing=%0d coverage=%f",
        group_comment, point_comment, overlap, missing, coverage);
  end
endmodule


// ==== sv_covergroup_type_option_procedural ====
// IEEE 1800-2023 19.7.1: the type options other than strobe and
// real_interval can be set procedurally at any time, as
// cg::type_option.m and cg::item::type_option.m; they belong to the
// covergroup type, not to an instance.
//   With type_option.merge_instances = 1, the type coverage is that of the
//   merged instance (19.11.3), whose coverpoints weigh their
//   type_option.weight. g covers 4 of 4 bins of a (100%) and 2 of 4 of b
//   (50%): (1 * 100 + 1 * 50) / 2 = 75; after cg::b::type_option.weight = 3:
//   (1 * 100 + 3 * 50) / 4 = 62.5. The instance's coverage keeps its own
//   option.weight values: (100 + 50) / 2 = 75. A type goal of 60 is read
//   back and does not scale the coverage (19.11).
module sv_covergroup_type_option_procedural;
  covergroup cg with function sample(input bit [1:0] x, input bit [1:0] y);
    type_option.merge_instances = 1;
    a: coverpoint x { bins v[] = {0, 1, 2, 3}; }
    b: coverpoint y { bins v[] = {0, 1, 2, 3}; }
  endgroup
  cg g = new;
  real before_value, after, instance_after;
  int b_weight, g_b_weight, goal, group_weight;
  string comment;
  initial begin
    g.sample(0, 0);
    g.sample(1, 1);
    g.sample(2, 0);
    g.sample(3, 1);
    before_value = cg::get_coverage();
    cg::b::type_option.weight = 3;
    cg::type_option.goal = 60;
    cg::type_option.weight = 4;
    cg::type_option.comment = "merged";
    after = cg::get_coverage();
    instance_after = g.get_inst_coverage();
    b_weight = cg::b::type_option.weight;
    g_b_weight = g.b.option.weight;
    goal = cg::type_option.goal;
    group_weight = cg::type_option.weight;
    comment = cg::type_option.comment;
    if (before_value == 75.0 && after == 62.5 && instance_after == 75.0
        && b_weight == 3 && g_b_weight == 1 && goal == 60
        && group_weight == 4 && comment == "merged")
      $display("PASS");
    else
      $display("FAIL before_value=%f after=%f inst=%f b=%0d/%0d goal=%0d weight=%0d comment=%s",
        before_value, after, instance_after, b_weight, g_b_weight, goal,
        group_weight, comment);
  end
endmodule


// ==== sv_deferred_assertion_capture ====
// IEEE 1800-2023 16.4 and 16.4.1: the actuals of an observed deferred
// assertion's action that are passed by value, "including function calls,
// shall be fully evaluated at the instant the deferred assertion expression
// is evaluated"; the call and "the current values of its input arguments"
// are queued, and the call runs in the Reactive region.  An actual passed to
// a ref formal uses the current value of its variable in the Reactive region.
//
// Part 1 (time 0): the assertion passes with x == 1; every later assignment
// below runs in the same Active region, before the Reactive region runs the
// queued call.  The call therefore sees the values at assertion time:
//   a = x = 1, b = y + 1 = 3, str = s = "one", f = next_value() = 10 (the
//   function ran once, at the assertion, so fcalls == 1), w = wide as first
//   assigned, p = pair as first assigned.
// The ref actual `shared` is read in the Reactive region: 77, its last value.
// Part 2 (time 1): the assertion fails with x == 4, so the else call is
// queued with the values then (x = 4, y = 5, "four", next_value() = 20); the
// assignments after it do not reach the call.  log_text receives
// $sformatf("x=%0d s=%s", x, s) evaluated at assertion time: "x=4 s=four".
// The $display action prints "cap x=4 y=5 s=four" in the Reactive region
// (printed line, not checked by the self-check).
module sv_deferred_assertion_capture;
  timeunit 1ns; timeprecision 1ns;
  typedef struct packed { logic [7:0] hi; logic [7:0] lo; } pair_t;
  int x, y, fcalls, calls, failures;
  int shared = 5;
  string s;
  logic [127:0] wide;
  pair_t pair;
  int r_a, r_b, r_f, r_ref;
  string r_s, r_text;
  logic [127:0] r_wide;
  pair_t r_pair;

  function automatic int next_value();
    fcalls++;
    return fcalls * 10;
  endfunction

  task automatic record(input int a, input int b, input string str,
      input int f, input logic [127:0] w, input pair_t p, ref int live);
    r_a = a; r_b = b; r_s = str; r_f = f; r_wide = w; r_pair = p;
    r_ref = live;
    calls++;
  endtask

  task automatic log_text(input string text);
    r_text = text;
  endtask

  initial begin
    x = 1; y = 2; s = "one";
    wide = 128'h0123_4567_89ab_cdef_0011_2233_4455_6677;
    pair = '{hi: 8'hA1, lo: 8'hB2};
    shared = 5;
    assert #0 (x == 1) record(x, y + 1, s, next_value(), wide, pair, shared);
    x = 100; y = 200; s = "two"; wide = ~wide;
    pair = '{hi: 8'h00, lo: 8'hFF};
    shared = 77;
    #1;
    if (calls != 1) failures++;
    if (r_a != 1 || r_b != 3) failures++;
    if (r_s != "one") failures++;
    if (r_f != 10 || fcalls != 1) failures++;
    if (r_wide != 128'h0123_4567_89ab_cdef_0011_2233_4455_6677) failures++;
    if (r_pair.hi != 8'hA1 || r_pair.lo != 8'hB2) failures++;
    if (r_ref != 77) failures++;

    x = 4; y = 5; s = "four";
    assert #0 (x == 0) $display("unused pass");
      else record(x, y, s, next_value(), wide, pair, shared);
    assert #0 (x == 4) log_text($sformatf("x=%0d s=%s", x, s));
    assert #0 (x == 4) $display("cap x=%0d y=%0d s=%s", x, y, s);
    x = 9; y = 9; s = "nine"; wide = '0;
    pair = '{hi: 8'h11, lo: 8'h22};
    shared = 1;
    #1;
    if (calls != 2) failures++;
    if (r_a != 4 || r_b != 5) failures++;
    if (r_s != "four") failures++;
    if (r_f != 20 || fcalls != 2) failures++;
    if (r_wide != ~128'h0123_4567_89ab_cdef_0011_2233_4455_6677) failures++;
    if (r_pair.hi != 8'h00 || r_pair.lo != 8'hFF) failures++;
    if (r_ref != 1) failures++;
    if (r_text != "x=4 s=four") failures++;

    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_deferred_assertion_disable_flush ====
// IEEE 1800-2023 16.4.2 and 16.4.4: a deferred assertion flush point is
// reached when the outermost scope of the process is disabled, so the
// pending report of the failed assertion in `worker` never runs; the
// assertion in `kept` is not disabled and its report runs in the Reactive
// region.  Expected: dropped == 0, kept_runs == 1.
module sv_deferred_assertion_disable_flush;
  timeunit 1ns; timeprecision 1ns;
  int dropped, kept_runs, failures;

  task automatic note_dropped; dropped++; endtask
  task automatic note_kept; kept_runs++; endtask

  initial begin : worker
    assert #0 (1'b0) else note_dropped();
    disable worker;
  end

  initial begin : kept
    assert #0 (1'b0) else note_kept();
  end

  initial begin
    #1;
    if (dropped != 0) failures++;
    if (kept_runs != 1) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL dropped %0d kept %0d", dropped, kept_runs);
  end
endmodule


// ==== sv_deferred_assertion_display_actions ====
// IEEE 1800-2023 16.4: the pass and fail statements of a deferred assertion
// are each a single subroutine call, a system task included.  An observed
// deferred assertion (#0) runs its action in the Reactive region; a final
// deferred assertion runs it in the Postponed region, where $display is
// legal (4.4.2.9).  Expected simulation output, derived from 16.4.1:
//   t=0 Reactive: "obs settled pass", "cover hit" (each statement's own
//        report; the values were sampled when the statement ran, 16.4);
//   t=0 Postponed: "final fail" (glitch is 1 when the final assertion
//        ran, so !glitch fails);
//   t=1 Reactive: "obs fail" (ok is 0), then "PASS".
// The self-check inspects only the counters the task actions maintain;
// the $display lines are the printed evidence of the scheduling above.
module sv_deferred_assertion_display_actions;
  timeunit 1ns; timeprecision 1ns;
  logic glitch;
  logic ok = 1'b1;
  int passes = 0;
  int fails = 0;
  int failures = 0;

  task automatic note_pass;
    passes++;
  endtask
  task automatic note_fail;
    fails++;
  endtask

  initial begin
    // glitch is 0 when the first assertion runs: it fails, note_fail runs
    // in the Reactive region.  The third passes: note_pass runs.
    glitch = 1'b0;
    assert #0 (glitch) note_pass(); else note_fail();
    glitch = 1'b1;
    assert #0 (glitch) $display("obs settled pass");
      else $display("obs settled fail");
    assert #0 (glitch) note_pass();
      else note_fail();
    // A $display action: a failing assertion runs the else statement.
    assert final (!glitch) $display("final pass");
      else $display("final fail");
    cover #0 (glitch) $display("cover hit");
    assume #0 (ok) else $display("assume fail");
    #1;
    // Both observed task actions have run; the $display ones printed.
    if (passes != 1 || fails != 1) failures++;
    ok = 1'b0;
    assert #0 (ok) $display("obs pass");
      else $display("obs fail");
    #1;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_deferred_assertion_final_task ====
// IEEE 1800-2023 16.4: a final deferred assertion's action may be any
// subroutine "that may be legally called in the Postponed region" (4.4.2.9),
// so a user task that only reads and prints is accepted.  By-value actuals
// (x, s and the function call) are evaluated when the assertion is: a = 3,
// str = "three", f = next_value() = 10 (called once).  The ref actual
// `shared` is read in the Postponed region, after the later assignment:
// live = 99.  The task cannot write a variable (that is illegal in the
// Postponed region), so it reports its own verdict: it prints PASS when it
// sees exactly these values.  The final assertion in `second` fails with
// else-action `verdict_fail`, queued at time 1 with y = 7, and prints PASS
// only when it sees 7.
module sv_deferred_assertion_final_task;
  timeunit 1ns; timeprecision 1ns;
  int x, y, fcalls;
  int shared = 1;
  string s;

  function automatic int next_value();
    fcalls++;
    return fcalls * 10;
  endfunction

  task automatic verdict(input int a, input string str, input int f,
      ref int live);
    if (a == 3 && str == "three" && f == 10 && live == 99)
      $display("PASS");
    else
      $display("FAIL a=%0d s=%s f=%0d live=%0d", a, str, f, live);
  endtask

  task automatic verdict_fail(input int v);
    if (v == 7) $display("PASS");
    else $display("FAIL second v=%0d", v);
  endtask

  initial begin
    x = 3; s = "three"; shared = 2;
    assert final (x == 3) verdict(x, s, next_value(), shared);
      else $display("FAIL first assertion failed");
    x = 50; s = "fifty"; shared = 99;
    #1;
    y = 7;
    assert final (y == 0) $display("FAIL second assertion passed");
      else verdict_fail(y);
    y = 8;
  end
endmodule


// ==== sv_deferred_assertion_flush_task ====
// IEEE 1800-2023 16.4.2: a process that resumes from an event control
// reaches a deferred assertion flush point, which clears its deferred
// assertion report queue: pending reports "will not be executed".
// At time 1 the driver sets a = 1, then (after #0, so the always block runs
// first) a = 0.  The always block runs twice in the time step:
//   run 1: a == 1, the assertion passes; report_pass(1) is queued;
//   run 2: the process resumed from @(a), so the queue is flushed (the
//          pass report never runs); a == 0, the assertion fails and
//          report_fail(0) is queued.
// The Observed region matures only the second report: passes == 0 and
// fails == 1 with last_fail == 0.
module sv_deferred_assertion_flush_task;
  timeunit 1ns; timeprecision 1ns;
  logic a = 1'b0;
  int passes, fails, last_pass, last_fail, failures;

  task automatic report_pass(input int v);
    passes++;
    last_pass = v;
  endtask
  task automatic report_fail(input int v);
    fails++;
    last_fail = v;
  endtask

  always @(a) begin
    assert #0 (a == 1'b1) report_pass(int'(a)); else report_fail(int'(a));
  end

  initial begin
    last_fail = -1;
    #1;
    a = 1'b1;
    #0;
    a = 1'b0;
    #1;
    if (passes != 0) failures++;
    if (fails != 1) failures++;
    if (last_fail != 0) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL passes %0d fails %0d last_fail %0d", passes, fails, last_fail);
  end
endmodule


// ==== sv_deferred_assertion_flush_unrun_site ====
// IEEE 1800-2023 16.4.2: resuming from an event control clears the whole
// deferred assertion report queue of the process, including the report of
// an assertion statement that the new activation does not run.
// At time 1 the driver sets a = 1, then (after #0, so the always block runs
// first) a = 0.
//   run 1: a == 1 runs site A; its report (site_a) is queued;
//   run 2: the process resumed from @(a): the queue is flushed, so the
//          site A report is gone although site A is not run again; a == 0
//          runs site B; its report (site_b) is queued.
// Expected: a_runs == 0, b_runs == 1.
module sv_deferred_assertion_flush_unrun_site;
  timeunit 1ns; timeprecision 1ns;
  logic a = 1'b0;
  int a_runs, b_runs, failures;

  task automatic site_a; a_runs++; endtask
  task automatic site_b; b_runs++; endtask

  always @(a) begin
    if (a) begin
      assert #0 (1'b1) site_a();
    end else begin
      assert #0 (1'b1) site_b();
    end
  end

  initial begin
    #1;
    a = 1'b1;
    #0;
    a = 1'b0;
    #1;
    if (a_runs != 0) failures++;
    if (b_runs != 1) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL a_runs %0d b_runs %0d", a_runs, b_runs);
  end
endmodule


// ==== sv_deferred_assertion_loop_keeps_reports ====
// IEEE 1800-2023 16.4.1, 16.4.2: every evaluation of a deferred assertion
// queues its own pending report, and only the listed flush points (resume
// from an event control or wait, an always_comb wake, disable of the
// outermost scope) clear the queue.  A loop that runs the same assertion
// statement three times in one activation, with no suspension, therefore
// keeps all three reports, each with the argument value of its own
// evaluation:
//   i = 1: passes (i != 2) -> note_pass(1)
//   i = 2: fails           -> note_fail(2)
//   i = 3: passes          -> note_pass(3)
// Expected: passes == 2, pass_sum == 4, fails == 1, last_fail == 2.
module sv_deferred_assertion_loop_keeps_reports;
  timeunit 1ns; timeprecision 1ns;
  int passes, pass_sum, fails, last_fail, failures;

  task automatic note_pass(input int v);
    passes++;
    pass_sum += v;
  endtask
  task automatic note_fail(input int v);
    fails++;
    last_fail = v;
  endtask

  initial begin
    for (int i = 1; i <= 3; i++)
      assert #0 (i != 2) note_pass(i); else note_fail(i);
    #1;
    if (passes != 2) failures++;
    if (pass_sum != 4) failures++;
    if (fails != 1) failures++;
    if (last_fail != 2) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL passes %0d sum %0d fails %0d last %0d",
        passes, pass_sum, fails, last_fail);
  end
endmodule


// ==== sv_deferred_assertion_methods ====
// IEEE 1800-2023 16.4, 16.4.1: the action of an observed deferred assertion
// may be a task method or a void function method, and its by-value actuals
// (a queue included) are copied when the assertion is evaluated.  At time 0
// v == 5 and items == {7, 8, 9}; both are changed in the same Active region
// before the Reactive region runs the queued calls.  Derived results:
//   add(v, items):  total += 5, calls = 1, last_size = 3, last_first = 7
//   note(v):        total += 5 * 1000
//   total == 5005.
module sv_deferred_assertion_methods;
  timeunit 1ns; timeprecision 1ns;
  class counter;
    int total, calls, last_size, last_first;
    task automatic add(input int v, input int q_in[$]);
      total += v;
      calls++;
      last_size = q_in.size();
      last_first = q_in[0];
    endtask
    function void note(input int v);
      total += v * 1000;
    endfunction
  endclass
  counter c;
  int items[$];
  int v;
  int failures;

  initial begin
    c = new;
    v = 5;
    items = '{7, 8, 9};
    assert #0 (v == 5) c.add(v, items);
    assert #0 (v == 5) c.note(v);
    v = 6;
    items = '{1};
    #1;
    if (c.total != 5005) failures++;
    if (c.calls != 1) failures++;
    if (c.last_size != 3) failures++;
    if (c.last_first != 7) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d total %0d", failures, c.total);
  end
endmodule


// ==== sv_deferred_assertion_started_action_runs ====
// IEEE 1800-2023 16.4.1: a pending report matures in the Observed region,
// and "once a report matures, it may no longer be flushed"; its subroutine
// call runs in the Reactive region. A flush point (16.4.2) reached later
// clears only the reports still pending, so an action task that started and
// waits runs to its end.
//   time 1: a = 1 wakes the always block; its report matures, act() starts
//           (started == 1) and waits #2;
//   time 2: a = 0 wakes the always block again (a flush point); the first
//           act() has started and keeps running; the new report matures and
//           a second act() starts (started == 2);
//   time 3, 4: the two calls finish (finished == 2).
module sv_deferred_assertion_started_action_runs;
  timeunit 1ns; timeprecision 1ns;
  logic a = 1'b0;
  int started, finished, failures;

  task automatic act;
    started++;
    #2;
    finished++;
  endtask

  always @(a) begin
    assert #0 (1'b1) act();
  end

  initial begin
    #1;
    a = 1'b1;
    #1;
    a = 1'b0;
    #3;
    if (started != 2) failures++;
    if (finished != 2) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL started %0d finished %0d", started, finished);
  end
endmodule


// ==== sv_disable_called_task_activations ====
//
// Disabling a named block ends the tasks it called (IEEE 1800-2023 9.6.2):
// "all activities enabled within the named block ... shall be terminated as
// well". A thread suspended in a task the block called, however deep, resumes
// after the block; a task called from the block may disable it; automatic
// frames of the ended calls restore their caller's variables; fork children
// started inside the called task end with it.
module sv_disable_called_task_activations;
  int errors = 0;
  int reached = 0;

  // 1. A wait inside a task called from the block, disabled by another process.
  task automatic slow(input int d);
    int k;
    k = d;
    #10;
    reached = reached + 1;
    $display("FAIL: slow resumed after its block was disabled (k=%0d)", k);
  endtask

  // 2. Nested calls.
  task automatic inner_wait();
    #10;
    reached = reached + 1;
    $display("FAIL: inner_wait resumed after the block was disabled");
  endtask
  task automatic outer_call();
    inner_wait();
    reached = reached + 1;
    $display("FAIL: outer_call continued after the block was disabled");
  endtask

  // 3. A task called from the block disables it.
  int n = 0;
  task check();
    n = n + 1;
    if (n == 3) disable lp;
    if (n > 3) $display("FAIL: check ran after its block was disabled");
  endtask

  // 4. Recursion: the outermost call inside the block ends every activation
  // it started, and the caller's automatic variable is its own again.
  int seen_k = -1;
  int rec_after = 0;
  task automatic rec(input int depth);
    int k;
    k = depth;
    if (depth > 0) begin : rb
      rec(depth - 1);
      rec_after = rec_after + 1;
    end else begin
      #10;
      rec_after = rec_after + 1;
    end
    if (depth == 2) seen_k = k;
  endtask

  // 5. A fork child started inside the called task ends with the block.
  int ticks = 0;
  task automatic spawner();
    fork
      forever #1 ticks = ticks + 1;
    join_none
    #100;
  endtask

  bit after1, after2, after5;
  initial begin
    begin : b1
      slow(1);
      $display("FAIL: b1 continued after slow");
    end
    after1 = 1;
  end
  initial #5 disable b1;

  initial begin
    begin : b2
      outer_call();
      $display("FAIL: b2 continued after outer_call");
    end
    after2 = 1;
  end
  initial #5 disable b2;

  initial begin
    begin : lp
      forever begin
        #1 check();
      end
    end
    if (n != 3) begin
      $display("FAIL: lp ended with n=%0d, want 3", n);
      errors = errors + 1;
    end
  end

  initial rec(2);
  initial #5 disable rec.rb;

  int ticks_at_disable;
  initial begin
    begin : b5
      spawner();
    end
    after5 = 1;
  end
  initial begin
    #5 disable b5;
    ticks_at_disable = ticks;
  end

  initial begin
    #50;
    if (!after1 || !after2 || !after5) begin
      $display("FAIL: a disabled block did not resume after it (%0b%0b%0b)",
        after1, after2, after5);
      errors = errors + 1;
    end
    if (reached != 0) errors = errors + 1;
    if (seen_k != 2) begin
      $display("FAIL: rec(2) saw k=%0d after its block, want 2", seen_k);
      errors = errors + 1;
    end
    if (rec_after != 0) begin
      $display("FAIL: %0d ended rec activations continued", rec_after);
      errors = errors + 1;
    end
    if (ticks != ticks_at_disable || ticks == 0) begin
      $display("FAIL: the fork child ticked %0d times, %0d at the disable",
        ticks, ticks_at_disable);
      errors = errors + 1;
    end
    if (errors == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== bf_r5_sv_display_replay_20261208 ====
// IEEE 1800-2017 21.2.1, 21.2.1.6, 9.2: processes that display text and
// values (and one that displays its own scope with %m) behave the same in
// every instance of a generate loop (each instance replays one lowered body
// when its lowering names no instance: REPLAN R5 S7). Instances with equal
// parameters and with different ones. Expected values from Vivado xsim
// 2025.2.1.
module dr_leaf #(parameter int K = 1) (input logic clk);
  logic [7:0] q = 8'd0;
  int shown = 0;
  initial $display("dr_leaf K=%0d", K);
  always @(posedge clk) begin
    q <= q + 8'(K);
    if (q > 8'd250) $display("dr_leaf wrap %0d at %0t", q, $time);
    shown <= shown + 1;
  end
  always @(posedge clk) if (q == 8'd200) $display("%m reached %0d", q);
endmodule

module top;
  logic clk = 0;
  for (genvar i = 0; i < 4; i++) begin : g
    dr_leaf #(.K(i < 2 ? 2 : i)) l(clk);
  end
  initial begin
    repeat (3) begin
      #5 clk = 1;
      #5 clk = 0;
    end
    if (g[0].l.q != 6 || g[1].l.q != 6 || g[2].l.q != 6 || g[3].l.q != 9
        || g[0].l.shown != 3 || g[3].l.shown != 3)
      $display("FAIL %0d %0d %0d %0d %0d %0d", g[0].l.q, g[1].l.q, g[2].l.q,
        g[3].l.q, g[0].l.shown, g[3].l.shown);
    else
      $display("PASS");
    $finish;
  end
endmodule


// ==== sv_display_unknown_time ====
// IEEE 1800-2023 6.11, 21.2.1.3: time is a 4-state integer type, so a time
// value with unknown bits displays as an integral decimal value does: all
// bits x is x, all bits z is z, some bits x is X and some bits z (none x) is
// Z, under %d and under %t alike; %t right-justifies it in the $timeformat
// minimum field width (20 by default, here then 8), without the unit suffix
// (owner decision 2026-11-13: 21.2.1.3 gives no %t rule).
module sv_display_unknown_time;
  time unset, all_z, some_x, some_z, known;
  reg [63:0] wide_x;
  initial begin
    all_z = 'z;
    some_x = 64'h0000_0000_0000_000x;
    some_z = 64'h0000_0000_0000_000z;
    known = 42;
    wide_x = 'x;
    if ($sformatf("%0d", unset) == "x" && $sformatf("%0t", unset) == "x"
        && $sformatf("%0d", all_z) == "z" && $sformatf("%0t", all_z) == "z"
        && $sformatf("%0d", some_x) == "X" && $sformatf("%0t", some_x) == "X"
        && $sformatf("%0d", some_z) == "Z" && $sformatf("%0t", some_z) == "Z"
        && $sformatf("%0t", wide_x) == "x" && $sformatf("%0t", known) == "42"
        && $sformatf("%t", unset) == "                   x") begin
      $timeformat(0, 0, " s", 8);
      if ($sformatf("%t", unset) == "       x")
        $display("PASS");
      else
        $display("FAIL [%t]", unset);
    end
    else
      $display("FAIL [%0d|%0t] [%0d|%0t] [%0d|%0t] [%0d|%0t] [%0t] [%0t]",
        unset, unset, all_z, all_z, some_x, some_x, some_z, some_z, wide_x,
        known);
  end
endmodule


// ==== sv_event_iff_and_local_parameters ====
// IEEE 1800-2017 9.4.2: an event control with an `iff` guard waits until
// the event occurs while the guard is true; 6.20.1: a parameter declared
// in a procedural block without a type is an integer; 21.2.1.7: `%s` of a
// packed value prints its characters.
module sv_event_iff_and_local_parameters;
  timeunit 1ns; timeprecision 1ns;
  logic clk = 0;
  logic en = 0;
  int count = 0;
  int guarded = 0;

  always #5 clk = ~clk;

  initial begin
    repeat (2) @(posedge clk iff en) guarded++;
  end

  always @(posedge clk) count++;

  initial begin
    #12 en = 1;
    #40;
    begin : local_block
      localparam step = 3;
      if (step + 1 != 4) $display("FAIL local parameter %0d", step);
    end
    if (guarded != 2) $display("FAIL guarded %0d", guarded);
    else if (count < 4) $display("FAIL count %0d", count);
    else $display("%s", 32'h50415353);
    $finish;
  end
endmodule


// ==== sv_final_procedure_termination ====
// IEEE 1800-2017 9.2.3: a final procedure may call $finish or $stop, which
// end the simulation at once; here the check that would call $stop passes.
module sv_final_procedure_termination;
  int count = 0;

  initial begin
    repeat (3) #1 count++;
    $finish;
  end

  final begin
    if (count != 3) $stop;
    if (count == 3) $display("PASS");
    else $display("FAIL count %0d", count);
  end
endmodule


// ==== sv_force_switches_and_strengths ====
// IEEE 1800-2017 10.6.2: a force keeps its expression applied until it is
// released, and overrides a procedural assign; 23.3.3: an inout port
// connected to a bit-select joins the selected net; 28.8: a tran passes
// values both ways, including high impedance; 21.2.1.5: %v shows a net's
// strength.
module buffer_driver(inout wire pin, input wire value, input wire enable);
  assign pin = enable ? value : 1'bz;
endmodule

module sv_force_switches_and_strengths;
  wire [1:0] forced_net;
  assign forced_net = 2'd0;
  reg [1:0] source;
  reg held;
  reg target;

  wire [3:0] bus;
  reg drive_value, drive_enable;
  buffer_driver driver(bus[1], drive_value, drive_enable);

  wire left, right;
  reg left_value;
  assign left = left_value;
  tran link(left, right);

  wire pulled;
  assign (pull1, strong0) pulled = 1'b1;

  int failures = 0;

  initial begin
    force forced_net = source;
    source = 2'd1;
    #1 if (forced_net !== 2'd1) failures++;
    source = 2'd2;
    #1 if (forced_net !== 2'd2) failures++;
    release forced_net;
    #1 if (forced_net !== 2'd0) failures++;

    held = 1'b0;
    force target = 1'b1;
    assign target = held;
    #1 if (target !== 1'b1) failures++;
    release target;
    #1 if (target !== 1'b0) failures++;
    deassign target;

    drive_value = 1'b1;
    drive_enable = 1'b1;
    #1 if (bus !== 4'bzz1z) failures++;
    drive_enable = 1'b0;
    #1 if (bus !== 4'bzzzz) failures++;

    left_value = 1'b1;
    #1 if (right !== 1'b1) failures++;
    left_value = 1'bz;
    #1 if (right !== 1'bz) failures++;

    if ($sformatf("%v", pulled) != "Pu1") failures++;

    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== m45_sv_foreach_element_rank ====
// IEEE 1800-2023 12.7.3, 20.7, 6.11.1, 7.4.1: a foreach loop variable may
// select each dimension of its array, an integral element's own included:
// an enumeration and a packed structure or union are integral (6.11.1),
// and the array query functions describe a dimension of an integral type
// (20.7), so each has one, as an integer atom does (owner Q-m45-33). A
// packed array over an enumeration has its own dimensions and the
// enumeration's (7.4.1 allows enumerated types as packed array elements).
// F-K-SV80: packed dimensions over a typedef of packed dimensions over an
// enumeration (`pair_t [2:0]`) composed without the enumeration's 32 bits
// (6 instead of 192). Vivado xsim 2025.2.1 rejects packed dimensions over
// an enumeration (VRFC 10-3184, against 7.4.1) and a second loop variable
// over a packed structure element (VRFC 10-9240); it accepts one over an
// enumeration element.
module top_c1;
  typedef enum {A0, A1} ei_t;
  typedef enum logic [3:0] {B0, B1} el_t;
  typedef struct packed { bit [3:0] a; bit [3:0] b; } ps_t;
  typedef union packed { bit [7:0] a; byte b; } pu_t;
  typedef ei_t [1:0] pair_t;
  ei_t ei[2];
  el_t el[2];
  ei_t [1:0] epa[2];
  ps_t ps[2];
  pu_t pu[2];
  ps_t [1:0] pspa[2];
  pair_t [2:0] nest[2];
  pair_t [2:0] packed_nest;
  int errors;
  task check(string what, int got, int expected);
    if (got != expected) begin
      $display("FAIL %s: %0d, expected %0d", what, got, expected);
      errors++;
    end
  endtask
  initial begin
    int n_ei, n_el, n_epa, n_ps, n_pu, n_pspa, n_nest, ones;
    ps[1] = 8'hA5;
    foreach (ei[i, j]) n_ei++;
    foreach (el[i, j]) n_el++;
    foreach (epa[i, j, k]) n_epa++;
    foreach (ps[i, j]) begin n_ps++; if (i == 1 && ps[i][j]) ones++; end
    foreach (pu[i, j]) n_pu++;
    foreach (pspa[i, j, k]) n_pspa++;
    foreach (nest[i, j, k, l]) n_nest++;
    check("ei", n_ei, 64);
    check("el", n_el, 8);
    check("epa", n_epa, 128);
    check("ps", n_ps, 16);
    check("ps ones", ones, 4);
    check("pu", n_pu, 16);
    check("pspa", n_pspa, 32);
    check("nest", n_nest, 384);
    check("$bits(packed_nest)", $bits(packed_nest), 192);
    check("$dimensions(packed_nest)", $dimensions(packed_nest), 3);
    check("$size(packed_nest, 3)", $size(packed_nest, 3), 32);
    packed_nest[2][1] = A1;
    packed_nest[0][0] = A1;
    check("packed_nest[2][1]", packed_nest[2][1], 1);
    check("packed_nest[0][0]", packed_nest[0][0], 1);
    check("packed_nest[1][1]", packed_nest[1][1], 0);
    check("packed_nest bits", $countones(packed_nest), 2);
    if (errors == 0) $display("PASS");
  end
endmodule


// ==== be_sv_generate_iteration_parameter_read ====
// IEEE 1800-2023 23.6, 27.4: a parameter of a generate block is read from
// another scope by its hierarchical name; in a loop generate each iteration
// has its own, from its genvar value: u.g[1].R == 13 + 1.
// (Vivado xsim 2025.2.1 prints PASS.)
module child;
  if (1) begin : blk
    localparam int P = 7;
  end
  for (genvar i = 0; i < 2; i++) begin : g
    localparam int R = 13 + i;
  end
endmodule

module be_sv_generate_iteration_parameter_read;
  child u();
  int a, c0, c1;
  initial begin
    a = u.blk.P;
    c0 = u.g[0].R;
    c1 = u.g[1].R;
    if (a == 7 && c0 == 13 && c1 == 14) $display("PASS");
    else $display("FAIL %0d %0d %0d", a, c0, c1);
    $finish;
  end
endmodule


// ==== be_sv_generate_shared_label_arms ====
// IEEE 1800-2023 27.5, 23.6, 23.8: the alternative arms of a conditional
// generate may share a block label; only the elaborated arm exists, and a
// name through the label (`route.v`, `route.f()`, `route.t()`, and
// `a.route.v` from another scope) denotes that arm's declarations. Each
// instance elaborates its own arm and keeps its own static task variable.
// (Vivado xsim 2025.2.1 prints PASS.)
module leaf #(parameter bit L = 0);
  if (L) begin : route
    int v = 1;
    function automatic int f(); return 10; endfunction
    task automatic t(output int o); o = 100; endtask
  end else begin : route
    int v = 2;
    int calls;
    function automatic int f(); return 20; endfunction
    task t(output int o); calls++; o = 200 + calls; endtask
  end
  int r, w, k, k2;
  initial begin
    #1;
    r = route.f();
    w = route.v;
    route.t(k);
    route.t(k2);
  end
endmodule

module be_sv_generate_shared_label_arms;
  leaf #(.L(1)) a();
  leaf #(.L(0)) b();
  initial begin
    #2;
    if (a.route.v == 1 && b.route.v == 2 && a.r == 10 && b.r == 20
        && a.w == 1 && b.w == 2 && a.k == 100 && a.k2 == 100
        && b.k == 201 && b.k2 == 202 && b.route.calls == 2)
      $display("PASS");
    else
      $display("FAIL %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d",
        a.route.v, b.route.v, a.r, b.r, a.w, b.w, a.k, a.k2, b.k, b.k2,
        b.route.calls);
    $finish;
  end
endmodule
