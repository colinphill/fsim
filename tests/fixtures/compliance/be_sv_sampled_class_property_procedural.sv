// fsim: top=be_sv_sampled_class_property_procedural
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 16.5.1 and 16.9.3: in procedural code a sampled value
// function samples an object's property read through a static handle in the
// Preponed region; the clock of $rose and $fell is inferred from the
// procedure's event control. h.p rises at negedge 10 and falls at negedge
// 30, so $rose is true at posedge 15 only and $fell at posedge 35 only.
// $sampled(q.c) at each posedge is the count before that edge's
// nonblocking update: 0, 1, 2 at 5, 15, 25. (Vivado xsim 2025.2.1 prints
// rose t=15000, fell t=35000 and sampled = 0, 1, 2 at 5, 15, 25 ns.)
class C;
  bit p;
  int c;
endclass

module be_sv_sampled_class_property_procedural;
  bit clk;
  C h = new;
  C q;
  int rose_count, fell_count, errors;
  time rose_at, fell_at;
  always #5 clk = !clk;
  initial begin
    q = new;
    @(negedge clk) h.p = 1;
    @(negedge clk);
    @(negedge clk) h.p = 0;
  end
  always @(posedge clk) q.c <= q.c + 1;
  always @(posedge clk) begin
    if ($rose(h.p)) begin rose_count++; rose_at = $time; end
    if ($fell(h.p)) begin fell_count++; fell_at = $time; end
  end
  always @(posedge clk) if ($time > 0 && $time < 30) begin
    automatic int s = $sampled(q.c);
    if (s != q.c || s != ($time - 5) / 10) errors++;
  end
  initial begin
    #60;
    if (rose_count == 1 && rose_at == 15 && fell_count == 1 && fell_at == 35
        && errors == 0)
      $display("PASS");
    else
      $display("FAIL rose=%0d@%0t fell=%0d@%0t errors=%0d",
        rose_count, rose_at, fell_count, fell_at, errors);
    $finish;
  end
endmodule
