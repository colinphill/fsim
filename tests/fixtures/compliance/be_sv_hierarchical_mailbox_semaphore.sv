// fsim: top=be_sv_hierarchical_mailbox_semaphore
// SPDX-License-Identifier: Apache-2.0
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
