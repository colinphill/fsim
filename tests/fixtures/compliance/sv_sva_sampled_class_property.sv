// fsim: top=sv_sva_sampled_class_property
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 16.5.1: the sampled value of an object's property is its
// value in the Preponed region of the time slot, read through the objects
// the handles hold there; at time 0 it is the default sampled value: h's
// declaration assigns it an object, and each property's is its type's
// default. clk rises at 5, 15, 25, 35 (ticks k = 1..4) and falls at
// 10, 20, 30 (m = 1..3). At time 0 h.p = 7, h.q = 3 and h.in.v = 0, and
// Outer::last is h; each tick adds 1 to p and q and 10 to h.in.v in another
// process of the same time slot, so, whatever the order of the processes:
//   at tick k:  $sampled(h.p) = $sampled(Outer::last.p) = 6 + k,
//               $sampled(h.q) = 2 + k;
//   at fall m:  $sampled(h.p) = 7 + m.
// The fall at 20 replaces h.in by an object whose v is 500, in the slot of a
// reader of $sampled(h.in.v): that reader still reads the old object's 20.
// So $sampled(h.in.v) is 0, 10, 500, 510 at the ticks and 10, 20, 510 at
// the falls. At time 0 $sampled(h.p) is 0 and $sampled(h.q) is 4'bx. A
// procedural check compares $sampled(h.p) with $sampled(m_p), which the
// writer keeps equal to h.p: it passes at each of the 4 ticks. (A
// concurrent assertion shall not reference the non-static property h.p,
// 16.6; FSIM-ELAB-SVA-003.) At time 0 a sample is the default sampled
// value: h's is the object its declaration assigns, and a property's is its
// type's default, so h.in samples as null there and is not read at time 0
// (runtime_errors/be_sv_sampled_class_property_time_zero_null). (Vivado
// xsim 2025.2.1 differs from 16.5.1 here: it reads an object's property's
// current value for $sampled, failing 17 checks, and takes h as null at
// time 0 although its declaration assigns an object.)
class Inner;
  int v;
endclass

class Outer;
  static Outer last;
  Inner in;
  int p;
  logic [3:0] q;
endclass

module sv_sva_sampled_class_property;
  Outer h = new;
  Inner fresh;
  bit clk;
  int m_p;
  int errors = 0, ticks = 0, falls = 0, downs = 0, passes = 0;
  always #5 clk = ~clk;
  initial begin
    h.in = new;
    h.p = 7;
    h.q = 4'h3;
    m_p = 7;
    Outer::last = h;
    if ($sampled(h.p) !== 0) errors++;
    if ($sampled(h.q) !== 4'bxxxx) errors++;
  end
  always @(posedge clk) begin
    h.p = h.p + 1;
    h.q = h.q + 1;
    h.in.v = h.in.v + 10;
    m_p = h.p;
  end
  always @(posedge clk) begin
    ticks++;
    if ($sampled(h.p) != 6 + ticks) errors++;
    if ($sampled(Outer::last.p) != 6 + ticks) errors++;
    if ($sampled(h.q) !== 4'(2 + ticks)) errors++;
    if ($sampled(h.in.v) != (ticks <= 2 ? 10 * (ticks - 1) : 500 + 10 * (ticks - 3)))
      errors++;
  end
  always @(negedge clk) begin
    falls++;
    if (falls == 2) begin
      fresh = new;
      fresh.v = 500;
      h.in = fresh;
    end
  end
  always @(negedge clk) begin
    downs++;
    if ($sampled(h.p) != 7 + downs) errors++;
    if ($sampled(h.in.v) != (downs <= 2 ? 10 * downs : 510)) errors++;
  end
  always @(posedge clk)
    if ($sampled(h.p) == $sampled(m_p)) passes++; else errors++;
  initial begin
    #38;
    if (errors == 0 && ticks == 4 && downs == 3 && passes == 4)
      $display("PASS");
    else
      $display("FAIL errors %0d ticks %0d downs %0d passes %0d", errors, ticks,
        downs, passes);
    $finish;
  end
endmodule
