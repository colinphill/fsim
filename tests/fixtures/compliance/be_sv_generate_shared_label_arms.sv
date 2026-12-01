// fsim: top=be_sv_generate_shared_label_arms
// SPDX-License-Identifier: Apache-2.0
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
