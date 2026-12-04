// SPDX-License-Identifier: Apache-2.0
//
// The list items of the assertion control tasks (IEEE 1800-2023 20.11) name
// scopes and assertions by hierarchical names (23.6, 23.8) that elaboration
// resolves (gate BE R5): an element of an instance array and a loop
// generate block selected by constant indices (A.9.3), a named block, a
// nested named block, a task, a concurrent assertion, a named process
// block, an absolute name from the top, and names relative to the calling
// instance (leaf's own calls). 18 clock edges; each call holds 2 of them.
// Expected (hand-derived from 20.11, levels 0; edges at 5, 15, ..., 175):
// every leaf's own $assertoff(0, nb.n1) holds n1 off over 140..160 (2
// edges). u[1].nb off over 20..40 (n1, n2: 2 edges), g[0].l.nb.inner.n2
// over 40..60, u[0].tk.t1 over 60..80, g[1] (all five) over 80..100,
// u[0].pa and top.g[0].l.pb over 100..120, u[1].pb.p1 over 120..160 (4).
module leaf(input bit clk);
  bit one = 1'b1;
  int c1, c2, c3, c4, c5;
  task automatic tk();
    t1: assert (one) c3++;
  endtask
  always @(posedge clk) begin
    begin : nb
      n1: assert (one) c1++;
      begin : inner
        n2: assert (one) c2++;
      end
    end
    tk();
  end
  pa: assert property (@(posedge clk) one) c4++;
  always @(posedge clk) begin : pb
    p1: assert (one) c5++;
  end
  initial begin
    #140 $assertoff(0, nb.n1);
    #20 $asserton(0, nb);
  end
endmodule

module top;
  bit clk;
  always #5 clk = ~clk;
  leaf u[0:1] (clk);
  for (genvar i = 0; i < 2; i++) begin : g
    leaf l (clk);
  end
  initial begin
    #20 $assertoff(0, u[1].nb);
    #20 $asserton; $assertoff(0, g[0].l.nb.inner.n2);
    #20 $asserton; $assertoff(0, u[0].tk.t1);
    #20 $asserton; $assertoff(0, g[1]);
    #20 $asserton; $assertoff(0, u[0].pa, top.g[0].l.pb);
    #20 $asserton; $assertoff(0, u[1].pb.p1);
    #40 $asserton;
    #20;
    $display("inl u0 %0d %0d %0d %0d %0d", u[0].c1, u[0].c2, u[0].c3, u[0].c4, u[0].c5);
    $display("inl u1 %0d %0d %0d %0d %0d", u[1].c1, u[1].c2, u[1].c3, u[1].c4, u[1].c5);
    $display("inl g0 %0d %0d %0d %0d %0d", g[0].l.c1, g[0].l.c2, g[0].l.c3, g[0].l.c4, g[0].l.c5);
    $display("inl g1 %0d %0d %0d %0d %0d", g[1].l.c1, g[1].l.c2, g[1].l.c3, g[1].l.c4, g[1].l.c5);
    $finish;
  end
endmodule
