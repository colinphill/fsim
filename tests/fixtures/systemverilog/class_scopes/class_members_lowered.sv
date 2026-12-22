// SPDX-License-Identifier: Apache-2.0
// Class members the generated code runs without the host class executor:
// a pure virtual function with a string result dispatches to the object's
// class (IEEE 1800-2023 8.21), an instance constant is assigned in its
// class's constructor (8.19), a class-property mailbox's try_get is an
// expression (15.4.8), and an event property assigned another denotes the
// event that one holds (15.5.5). A class localparam built from another one
// reads its value, not uninitialized storage (8.25: `K::M` with `M = L * 3`),
// converted to its type (6.20.2), a signed initializer sign-extended
// (10.7), real and integral values converted (6.12.1, 6.12.2; realtime is
// real); a class constant read through a class
// scope is the selected specialization's: a typedef's actuals are its
// declaration's, not names at the read (6.18, 8.25.1), and a derived
// class reads its base specialization's localparams (8.25). A typedef of a
// typedef keeps the actuals bound where they were written (3.12.1, 6.18);
// a package typedef reads the names its package imports (26.3), and a
// static member through `this` or `super` is the running specialization's or
// its base's (8.11, 8.15); a string
// class constant has its specialization's value. The class of each
// module instance specializes its typedefs and bases with that instance's
// parameters, and the static properties of those specializations are
// initialized (6.22, 8.9, 8.25). A class constant whose initializer names
// another specialization through the class's own parameters folds with the
// actuals of the specialization read (8.25).
virtual class Shape;
  pure virtual function string name();
endclass

class Square extends Shape;
  virtual function string name();
    return "square";
  endfunction
endclass

class Circle extends Shape;
  virtual function string name();
    return "circle";
  endfunction
endclass

class Limit;
  const int max;
  function new(int m);
    max = m;
  endfunction
endclass

class Box;
  mailbox #(int) m;
  function new();
    m = new;
  endfunction
  function bit take(output int t);
    if (!m.try_get(t)) return 0;
    return 1;
  endfunction
endclass

class Events;
  event a, b;
  task join_b();
    a = b;
  endtask
endclass

class Kc;
  localparam int L = 4;
  localparam int M = L * 3;
  localparam byte SB = L * 50;
  localparam bit [3:0] N4 = L * 5;
  localparam int SN = 4'sb1000;
  localparam shortint SS = 8'sd200;
  localparam real KR = 2.5;
  localparam realtime KT = 2.5;
  localparam int KI = -2.5;
  localparam real KS = 4'sb1000;
  localparam shortreal KH = 1.25;
  localparam logic [99:0] KW = 1.0e25;
  localparam logic signed [99:0] KM = -1.0e25;
  typedef struct packed { logic [3:0] a; logic [3:0] b; } pair_t;
  localparam pair_t KP = '{a: 4'd3, b: 4'd5};
endclass

class CmV #(int W = 1);
  localparam int L = W * 2;
  localparam string T = "abc";
  static int s = W * 10;
  static function int f(); return W; endfunction
  static int q[$];
  static event ev;
  static task give(output int r); r = W; endtask
  function int own(); return this.s + this.f(); endfunction
  function int par(); return this.W; endfunction
endclass

class CmH #(int K = 1);
  CmV #(K + 1) h;
endclass

class CmT #(type T = CmV);
  T h;
  task read(output int v[3]);
    v[0] = h.s;
    v[1] = h.f();
    h.give(v[2]);
  endtask
endclass

class CmD extends CmV #(4);
  localparam int B = L + 100;
endclass

class CmQ #(int Z = 1);
  typedef CmV #(Z + 1) c_t;
  localparam int QL = c_t::L;
endclass

class CmE #(int V = 1);
  localparam int L2 = CmV#(V + 1)::L;
  localparam int X1 = CmV#(V)::W;
endclass

localparam int CmA = 3;
typedef CmV #(CmA) cm_u_t;
typedef CmQ #(7) cm_q_t;

package cm_j;
  parameter int iw = 6;
endpackage

package cm_k;
  import cm_j::*;
  typedef CmV #(iw) k_t;
endpackage

package cm_base;
  localparam int A = 3;
  class Cb #(int P = A + 2);
    static int s = P;
    static function int f(); return P; endfunction
    static task t(output int r); r = P; endtask
  endclass
  class Mid #(int Q = 2) extends Cb #(Q * 10 + A); endclass
endpackage

package cm_derived;
  localparam int A = 30;
  class Der #(int Q = 1) extends cm_base::Mid #(Q);
    task read(output int v[5]);
      v[0] = this.s;
      v[1] = this.f();
      this.t(v[2]);
      v[3] = super.s;
      super.t(v[4]);
    endtask
  endclass
endpackage

module cm_sub #(int A = 1);
  class K;
    typedef CmV #(A + 1) kt;
    static function int g(); return kt::s; endfunction
  endclass
  class B extends CmV #(A + 1);
  endclass
  initial begin
    #1;
    if (K::g() != (A + 1) * 10)
      $fatal(1, "an instance class's typedef static was not initialized: %0d", K::g());
    if (B::L != (A + 1) * 2)
      $fatal(1, "an instance class's base took no instance values: %0d", B::L);
  end
endmodule

// Classes of typedef_handles_elsewhere.
localparam int ThW = 3;
class ThC #(int N = 1);
  int d = N;
  static function int f(); return N; endfunction
  function int w(); return N; endfunction
endclass
typedef ThC #(ThW) th_t;
typedef ThC #(1) th_u;
class ThK;
  localparam int ThW = 30;
  th_t h;
  th_t a[2];
endclass
class ThB #(type X = int, type Y = X);
  X x;
endclass
typedef ThB #(ThC #(ThW)) th_b;
class ThTd extends th_b;
  localparam int ThW = 30;
  X g;
endclass
class ThOwn extends ThB #(ThC #(ThW));
  localparam int ThW = 30;
  X g;
  function X same(X a);
    X l;
    l = a;
    return l;
  endfunction
endclass
class ThMid extends ThB #(.X(ThC #(ThW)));
endclass
class ThFar extends ThMid;
  localparam int ThW = 30;
  X g;
  Y k;
endclass
class ThPass #(int K = 1) extends ThB #(ThC #(K));
endclass
class ThPar extends ThPass #(3);
  X g;
  function int made();
    X l;
    g = new;
    l = g;
    return l.d;
  endfunction
endclass
class ThS #(type th_u = int);
  th_u k;
endclass
class ThHide extends ThS #(ThC #(3));
  th_u g;
endclass
class ThBox #(type E = int);
  E e;
endclass

module top;
  import cm_k::*;
  localparam int CmA = 30;
  localparam int iw = 60;
  typedef cm_u_t cm_mu_t;
  cm_sub #(5) u5();
  cm_sub #(6) u6();
  Shape s[2];
  Limit l;
  Box q;
  Events e;
  int v;
  bit got;
  initial begin : class_localparam
    int m, m1;
    m = Kc::M;
    m1 = Kc::M + 1;
    if (m != 12 || m1 != 13)
      $fatal(1, "a class localparam built from another one read %0d %0d", m, m1);
  end
  initial begin : class_constant_values
    localparam int CmA = 300;
    int sb, n4, uw, ul, dl, db, dw, qw, sn, ss, el, ex, ql;
    real kr, kt, ks, kh;
    int ki;
    sb = Kc::SB;
    n4 = Kc::N4;
    uw = cm_u_t::W;
    ul = cm_u_t::L;
    dl = CmD::L;
    db = CmD::B;
    dw = CmV#()::W;
    qw = cm_q_t::c_t::W;
    sn = Kc::SN;
    ss = Kc::SS;
    el = CmE#(3)::L2;
    ex = CmE#(3)::X1;
    ql = cm_q_t::QL;
    kr = Kc::KR;
    kt = Kc::KT;
    ki = Kc::KI;
    ks = Kc::KS;
    kh = Kc::KH;
    if (sb != -56 || n4 != 4)
      $fatal(1, "a class localparam was not converted to its type: %0d %0d", sb, n4);
    if (uw != 3 || ul != 6)
      $fatal(1, "a typedef's class constants took names at the read: %0d %0d", uw, ul);
    if (dl != 8 || db != 108)
      $fatal(1, "a derived class read its base's localparams wrongly: %0d %0d", dl, db);
    if (dw != 1 || qw != 8)
      $fatal(1, "a value parameter through a specialization read %0d %0d", dw, qw);
    if (sn != -8 || ss != -56)
      $fatal(1, "a signed class constant initializer was not sign-extended: %0d %0d", sn, ss);
    if (kr != 2.5)
      $fatal(1, "a real class constant with a real initializer read %f", kr);
    if (kt != 2.5 || ki != -3 || ks != -8.0 || kh != 1.25)
      $fatal(1, "a class constant initializer was not converted between real and integral: %f %0d %f %f", kt, ki, ks, kh);
    if (Kc::KW != 100'd10000000000000000905969664
        || Kc::KM != -100'sd10000000000000000905969664)
      $fatal(1, "a real initializer of a 100-bit class constant read %0d %0d", Kc::KW, Kc::KM);
    kh = 1 ? Kc::KH : 0.0;
    if (kh != 1.25 || Kc::KP != 8'h35 || Kc::KP.b != 5)
      $fatal(1, "a shortreal class constant in a conditional or a pattern-initialized one read %f %h", kh, Kc::KP);
    if (el != 8 || ex != 3 || ql != 16)
      $fatal(1, "a class constant naming a specialization through its own parameters read %0d %0d %0d", el, ex, ql);
  end
  initial begin : typedef_chains
    automatic k_t h = new;
    automatic cm_derived::Der #(7) der = new;
    int sv[5];
    string t;
    t = CmV#(5)::T;
    if (cm_mu_t::f() != 3)
      $fatal(1, "a typedef of a typedef took names at its use: %0d", cm_mu_t::f());
    if (k_t::f() != 6)
      $fatal(1, "a package typedef did not read its import: %0d", k_t::f());
    if (h.own() != 66)
      $fatal(1, "a static member through this read another specialization: %0d", h.own());
    der.read(sv);
    foreach (sv[i])
      if (sv[i] != 73)
        $fatal(1, "a static member through this or super (read %0d) is not its base specialization's: %0d", i, sv[i]);
    if (t != "abc")
      $fatal(1, "a string class constant read '%s'", t);
  end
  // A static member through a handle is that of the class the handle's
  // declared type names (IEEE 1800-2023 8.9, 8.10, 8.25), whatever the
  // names in its actuals denote where the handle is used.
  initial begin : static_through_handles
    automatic k_t h;
    automatic cm_k::k_t ph;
    automatic CmV #(5) a[2];
    automatic CmV #(8) wr;
    automatic CmH #(6) o = new;
    automatic CmT #(CmV #(9)) d = new;
    automatic CmD der;
    automatic CmV #(9) nine = new;
    int r, dv[3];
    if (h.f() != 6 || ph.f() != 6 || h.s != 60 || h.W != 6)
      $fatal(1, "a static member through a typedef handle: %0d %0d %0d %0d", h.f(), ph.f(), h.s, h.W);
    h.give(r);
    if (r != 6)
      $fatal(1, "a static task through a typedef handle ran with %0d", r);
    if (a[1].f() != 5 || a[1].s != 50)
      $fatal(1, "a static member through an element handle: %0d %0d", a[1].f(), a[1].s);
    o.h.give(r);
    if (o.h.f() != 7 || o.h.s != 70 || r != 7)
      $fatal(1, "a static member through a property handle: %0d %0d %0d", o.h.f(), o.h.s, r);
    d.read(dv);
    if (dv[0] != 90 || dv[1] != 9 || dv[2] != 9)
      $fatal(1, "a static member through a type parameter handle: %0d %0d %0d", dv[0], dv[1], dv[2]);
    der.give(r);
    if (der.f() != 4 || der.s != 40 || r != 4)
      $fatal(1, "an inherited static member through a handle: %0d %0d %0d", der.f(), der.s, r);
    if (nine.par() != 9)
      $fatal(1, "a class parameter through this read %0d", nine.par());
    wr.s = 1;
    wr.s++;
    wr.q.push_back(3);
    if (CmV#(8)::s != 2 || CmV#(8)::q.size() != 1 || CmV#()::s != 10 || CmV#()::q.size() != 0)
      $fatal(1, "a write through a handle reached another class: %0d %0d %0d %0d",
        CmV#(8)::s, CmV#(8)::q.size(), CmV#()::s, CmV#()::q.size());
  end
  // A typedef's actuals are read where the typedef is declared (6.18), an
  // extends clause's where the clause is written; a type parameter a class
  // inherits names the type bound there (8.13, 8.25), whatever the names in
  // them denote where the type is used, and hides an outer typedef.
  initial begin : typedef_handles_elsewhere
    localparam int ThW = 30;
    automatic th_t h = new;
    automatic ThK k = new;
    automatic ThTd td = new;
    automatic ThOwn own = new;
    automatic ThFar far = new;
    automatic ThPar par = new;
    automatic ThHide hide = new;
    automatic ThBox #(th_t) box = new;
    if (h.f() != 3 || h.w() != 3 || k.h.f() != 3 || k.a[1].f() != 3 || box.e.f() != 3)
      $fatal(1, "a typedef's actual took a name at its use: %0d %0d %0d %0d %0d",
        h.f(), h.w(), k.h.f(), k.a[1].f(), box.e.f());
    own.g = new;
    own.x = own.same(own.g);
    if (own.x.w() != 3 || own.g.d != 3 || own.g.f() != 3)
      $fatal(1, "an inherited type parameter names another class: %0d %0d %0d", own.x.w(), own.g.d, own.g.f());
    td.g = new;
    if (td.g.w() != 3)
      $fatal(1, "a type parameter inherited through a typedef names another class: %0d", td.g.w());
    far.g = new;
    far.k = far.g;
    if (far.k.w() != 3 || far.g.d != 3)
      $fatal(1, "a type parameter inherited through a class in between names another class: %0d %0d", far.k.w(), far.g.d);
    if (par.made() != 3 || par.g.w() != 3)
      $fatal(1, "a type parameter bound by its class's own parameter names another class: %0d", par.g.w());
    hide.g = new;
    hide.k = hide.g;
    if (hide.k.w() != 3 || hide.g.d != 3)
      $fatal(1, "an inherited type parameter did not hide an outer typedef: %0d %0d", hide.k.w(), hide.g.d);
  end
  initial begin
    Square sq;
    Circle ci;
    sq = new;
    ci = new;
    s[0] = sq;
    s[1] = ci;
    $display("names %s %s", s[0].name(), s[1].name());
    l = new(7);
    $display("max %0d", l.max);
    q = new;
    got = q.take(v);
    $display("empty %0d", got);
    q.m.put(42);
    got = q.take(v);
    $display("took %0d %0d", got, v);
    e = new;
    e.join_b();
    fork
      begin
        @(e.a);
        $display("a at %0t", $time);
      end
      begin
        #5 ->e.b;
      end
    join
  end
endmodule
