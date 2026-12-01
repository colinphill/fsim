// fsim: top=be_sv_mailbox_put_conversions
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 15.4.9, 6.22.3, 13.5, 6.12.2, 8.15, 7.6: a message put
// into a parameterized mailbox is assigned to the mailbox type, so put
// takes any assignment compatible value: integral values of other widths
// (truncated), an enumeration value, a real value into an integral
// mailbox (rounded) and an integral one into a real mailbox, a derived
// class handle into a mailbox of its base, and a fixed-size array into a
// queue mailbox. get takes a variable of the mailbox type.
// (Vivado xsim 2025.2.1 prints PASS.)
typedef enum {R, G} c_t;
typedef int iq_t [$];
class Base; int k; endclass
class Derived extends Base; endclass
module be_sv_mailbox_put_conversions;
  mailbox #(logic [11:0]) ml = new;
  mailbox #(int) mi = new;
  mailbox #(real) mr = new;
  mailbox #(iq_t) mq = new;
  mailbox #(Base) mb = new;
  int i, j, k; real r, r2; c_t e; int fa [3]; iq_t q2; logic [11:0] l, l2;
  Derived dv; Base b;
  initial begin
    i = 7; r = 2.5; e = G; fa = '{1, 2, 3};
    ml.put(16'h1abc); ml.put(e);
    mi.put(r); mi.put(e);
    mr.put(i);
    mq.put(fa);
    dv = new; dv.k = 9; mb.put(dv);
    ml.get(l); ml.get(l2); mi.get(j); mi.get(k); mr.get(r2); mq.get(q2);
    mb.get(b);
    if (l == 12'habc && l2 == 1 && j == 3 && k == 1 && r2 == 7.0
        && q2.size() == 3 && q2[2] == 3 && b.k == 9 && b == dv)
      $display("PASS");
    else
      $display("FAIL %0h %0d %0d %0d %0.1f %0d %0d", l, l2, j, k, r2,
        q2.size(), b.k);
    $finish;
  end
endmodule
