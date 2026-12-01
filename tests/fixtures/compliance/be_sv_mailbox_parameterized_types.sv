// fsim: top=be_sv_mailbox_parameterized_types
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 15.4, 15.4.9, 6.18, 8.3: a parameterized mailbox declared
// through a typedef (the 15.4.9 example), with a class element named
// directly ($unit, package and module classes) or through a type
// parameter, an enumeration or unpacked structure element, and an element
// of an array of mailboxes (7.4) are constructed, and their put, get, peek
// and try_get take arguments of the mailbox type.
// (Vivado xsim 2025.2.1 prints PASS.)
typedef struct { int a; byte b; } s_t;
typedef enum {R, G} c_t;
class C; int x; endclass
package p; class D; int y; endclass endpackage
class W #(type T = int);
  mailbox #(T) m = new;
  task run(T v, output T o); m.put(v); m.get(o); endtask
endclass
module be_sv_mailbox_parameterized_types;
  class E; int z; endclass
  typedef mailbox #(string) s_mbox;
  s_mbox sm = new;
  mailbox #(int) mi = new;
  mailbox #(s_t) ms = new;
  mailbox #(c_t) me = new;
  mailbox #(C) mc = new;
  mailbox #(p::D) md = new;
  mailbox #(E) mE = new;
  mailbox #(bit [7:0]) mq [2];
  W #(C) w = new;
  string s; int i, n; s_t st; c_t e; bit [7:0] q;
  C c, c2, c3; p::D d, d2; E x, x2;
  initial begin
    mq[1] = new;
    sm.put("hello"); sm.get(s);
    i = 5; mi.put(i); n = mi.try_get(i);
    st.a = 3; ms.put(st); ms.peek(st); ms.get(st);
    me.put(G); me.get(e);
    c = new; c.x = 4; mc.put(c); mc.get(c2);
    d = new; d.y = 6; md.put(d); md.get(d2);
    x = new; x.z = 7; mE.put(x); mE.get(x2);
    w.run(c, c3);
    q = 8'h5a; mq[1].put(q); q = 0; mq[1].get(q);
    if (s == "hello" && i == 5 && n == 1 && st.a == 3 && e == G
        && c2.x == 4 && d2.y == 6 && x2.z == 7 && c3 == c && q == 8'h5a)
      $display("PASS");
    else
      $display("FAIL %s %0d %0d %0d %0d %0d %0d %0d %0h", s, i, n, st.a, e,
        c2.x, d2.y, x2.z, q);
    $finish;
  end
endmodule
