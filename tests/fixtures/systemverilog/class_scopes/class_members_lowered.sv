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

// Classes of typedef_owners_elsewhere.
class OwC #(int N = 1);
  static int s = N;
  static function int f(); return N; endfunction
  function int g(); return N; endfunction
  static task t(output int o); o = N; endtask
endclass
class OwD #(int W = 3);
  typedef OwC #(W) c_t;
endclass
typedef OwD #(5) ow_d;
class OwE extends OwD #(5);
  localparam int W = 30;
  static function int r(); return c_t::f(); endfunction
endclass
class OwP extends OwD;
  localparam int W = 30;
  static function int plain(); return c_t::f(); endfunction
  static function int scoped(); return OwP::c_t::f(); endfunction
endclass
class OwK #(int K = 2) extends OwD #(K + 1);
  localparam int W = 30;
  static function int plain(); return c_t::f(); endfunction
  static function int scoped(); return OwK::c_t::f(); endfunction
endclass
class OwKK extends OwK #(5);
  localparam int K = 9;
endclass
class OwF;
  localparam int W = 3;
  typedef OwC #(W) c_t;
endclass
class OwG #(int K = 1) extends OwF;
  localparam int W = 9;
endclass
class OwT #(int W = 3);
  typedef OwC #(W) c_t;
  static function int plain();
    localparam int W = 30;
    return c_t::f();
  endfunction
  static function int scoped();
    localparam int W = 30;
    return OwT::c_t::f();
  endfunction
  static function int empty();
    localparam int W = 30;
    return OwT#()::c_t::f();
  endfunction
  static function int handle();
    localparam int W = 30;
    OwT::c_t h = new;
    return h.g();
  endfunction
  static function int member();
    localparam int W = 30;
    return OwT::c_t::s;
  endfunction
  static function int constant();
    localparam int W = 30;
    return OwT::c_t::N;
  endfunction
endclass
class OwO #(int W = 3);
  class I;
    typedef OwC #(W) c_t;
    static function int f(); return W; endfunction
  endclass
  static function int r();
    localparam int W = 30;
    return I::c_t::f();
  endfunction
endclass
class OwQ #(int W = 3);
  class I;
    class J;
      static function int f(); return W; endfunction
    endclass
  endclass
endclass
class OwR #(int W = 3, type T = int);
  class I;
    int v = W;
    T x;
    class J;
      int v = W + 2;
    endclass
    J j = new;
    typedef OwC #(W) c_t;
    static function int f(); return W; endfunction
    function int b(); return $bits(x); endfunction
  endclass
  function int made(); I i = new; return i.v; endfunction
  function int inner(); I i = new; return i.j.v; endfunction
  function int bits(); I i = new; return i.b(); endfunction
endclass
class OwS extends OwR #(5, logic [6:0]);
  function int own(); I i = new; return i.v; endfunction
  static function int f(); return I::f(); endfunction
  static function int g(); return I::c_t::f(); endfunction
endclass
class OwA;
  localparam int W = 3;
  class I;
    typedef OwC #(W) c_t;
  endclass
endclass
class OwB extends OwA;
  localparam int W = 9;
endclass
class OwN #(type T = OwA);
  static function int f(); return T::I::f(); endfunction
  static function int g(); return T::I::c_t::f(); endfunction
endclass
class OwH #(type T = OwE);
  localparam int W = 30;
  static function int r(); return T::c_t::f(); endfunction
endclass
// Classes of class_selections: which specialization a selection names.
class SpC #(int N = 1);
  static int s = N;
  int v = N;
  static function int f(); return N; endfunction
  function int g(); return v; endfunction
endclass
class SpInit #(int N = 1);
  static int s = made();
  static function int made();
    if (N == 1)
      $fatal(1, "a default specialization the design never names ran its initializer");
    return N;
  endfunction
endclass
class SpNoDefault #(int N);
  static function int f(); return N; endfunction
endclass
typedef SpNoDefault #(4) sp_nd;
class I;
  int v = 1000;
endclass
class SpO #(int W = 3);
  typedef logic [W-1:0] w_t;
  class I;
    typedef logic [W-1:0] w_t;
    typedef SpC #(W) c_t;
    static int cnt = W;
    int v = W;
    static function int f(); return W; endfunction
  endclass
  class S #(int W = 7);
    static function int f(); return W; endfunction
  endclass
  static function int five(); return SpO#(5)::I::f(); endfunction
endclass
class SpE extends SpO #(5);
  function int made(); I i = new; return i.v; endfunction
endclass
class SpH #(int K = 2);
  SpC #(K) h = new;
  static SpC #(K) one = new;
  function SpC #(K) get(); return h; endfunction
  static function SpC #(K) single(); return one; endfunction
  function int a(); return get().f(); endfunction
  function int b(); return this.get().f(); endfunction
  function int c(); return single().f(); endfunction
  function int d(); return get().s; endfunction
  static function int preset(int x = SpC#(K)::f(), int y = SpH::one.v);
    return x * 10 + y;
  endfunction
endclass
class SpG extends SpH #(6);
  localparam int K = 70;
  function int e(); return super.get().f(); endfunction
endclass
typedef enum { SpAA, SpBB, SpCC } sp_en;
class SpDefault #(int B = 6, string N = "d", string M = {N, "x"}, sp_en E = SpBB,
                  type T = logic [B-1:0], int Z = $bits(T));
  static function int e(); return E; endfunction
  static function int z(); return Z; endfunction
  static function string m(); return M; endfunction
endclass
typedef SpDefault sp_default;
class SpRandom #(type T = int);
  rand T x;
endclass
class SpK #(type T = int);
  static function int k(); return T::f(); endfunction
endclass
module sp_sub #(int A = 1);
  typedef SpC #(A + 1) c_t;
  class L #(int W = A);
    class I;
      static int cnt = W;
      static function int f(); return W * 100 + A; endfunction
    endclass
  endclass
  int direct, through, nested, counted;
  initial begin
    direct = c_t::f();
    through = SpK#(c_t)::k();
    nested = L#(7)::I::f();
    L#(7)::I::cnt += A;
    counted = L#(7)::I::cnt;
  end
endmodule

// The value of a class parameter is its actual or default evaluated in the
// parameter's type, in the specialization that writes it (IEEE 1800-2023
// 6.20.2, 8.25, 10.8, 11.6.1).
package AvPkg;
  localparam bit [3:0] NARROW = 17;
  parameter byte SIGNED = 8'hff;
  localparam longint WIDE = 32'h7fffffff + 1;
endpackage
class AvInt #(int P = 0);
  static function int f(); return P; endfunction
endclass
class AvLong #(longint P = 0);
  static function longint f(); return P; endfunction
endclass
class AvTyped #(longint P = 1, byte B = 0, real R = 0, bit [3:0] N = 0);
  static int cnt;
  static function longint p(); return P; endfunction
  static function int b(); return B; endfunction
  static function real r(); return R; endfunction
  static function int n(); return N; endfunction
  static function int up(); cnt++; return cnt; endfunction
endclass
class AvPacked #(bit [3:0] N = 5, byte B = -1, bit [7:0] U = 200);
  typedef AvInt #({N, N}) joined;
  typedef AvInt #($bits(N)) bits;
  typedef AvInt #(~N) inverted;
  typedef AvInt #({1'b1, B}) mixed;
  typedef AvInt #((U + 8'd100) >> 1) sum;
  typedef AvInt #(N[2:1]) part;
endclass
class AvOverflow #(int A = 2147483647);
  typedef AvTyped #(A + 1, A, A / 2, A) t;
  typedef AvTyped #(.P(A + 64'd1), .B(8'hff), .N(-1)) u;
endclass
class AvContext #(int A = 8, longint P = A > 0 ? A + 2147483640 : 0, bit [63:0] T = ~4'd2,
    int Q = (4'd2 + 4'd14) / 4'd2, longint H = -8 >> 1);
  static function bit ok();
    return P == 64'd2147483648 && T == 64'hffff_ffff_ffff_fffd && Q == 8 && H == 64'h7fff_ffff_ffff_fffc;
  endfunction
endclass
class AvShift #(int P = -8 >> 1);
  static function int f(); return P; endfunction
endclass
class AvCast #(int P = 4'(15));
  static function int f(); return P; endfunction
endclass
class AvStatic;
  static function int g(int a); return a * 3; endfunction
  static function bit [3:0] n(int a); return a; endfunction
endclass
class AvCalled #(longint P = AvStatic::g(2) + 2147483647, int Z = {AvStatic::n(1), AvStatic::n(2)},
    int W = AvStatic::n(15) + 1);
  static function bit ok(); return P == 64'd2147483653 && Z == 18 && W == 16; endfunction
endclass
class AvText #(string A = "a", bit E = (A == "a"), bit G = (A > "aa"));
  static function int f(); return E * 10 + G; endfunction
endclass
class AvReal #(real R = 1.5);
  localparam real R2 = R * 2;
  static function real r(); return R2; endfunction
endclass
class AvThrough #(real R = 2.0, string N = "w");
  typedef AvReal #(R + 0.25) t;
  typedef SpDefault #(1, {N, "x"}) text_t;
endclass
class AvOuter #(int V = 0);
  class I;
    class J #(int W = 1);
      static function int f(); return V * 100 + W; endfunction
    endclass
    typedef J #(8) j8;
    static function int own(); return J #(4)::f(); endfunction
    static function int other(); return AvDerived::I::J #(4)::f(); endfunction
  endclass
endclass
class AvDerived extends AvOuter #(5);
endclass
class AvGrand extends AvDerived;
endclass
class AvBase #(int B = 2);
  int q = B;
  function int r(); return B; endfunction
  static function int s(); return B * 2; endfunction
endclass

// A random property of an enumeration type holds one of its members, negative
// and 64-bit ones and an unnamed type's included (IEEE 1800-2023 18.4, 6.19).
typedef enum int { AvNegative = -3, AvNext, AvAfter } av_negative_t;
typedef enum longint { AvLowest = 64'h8000_0000_0000_0000, AvOne = 1 } av_long_t;
typedef enum bit [63:0] { AvAllOnes = 64'hffff_ffff_ffff_ffff, AvFive = 5 } av_wide_t;
class AvRandom #(type T = int);
  rand T x;
  rand T q[2];
endclass
class AvEnums;
  rand av_negative_t e;
  rand av_long_t l;
  rand av_wide_t u;
  rand enum { AvTwo = 2, AvThree } unnamed;
  rand enum bit [3:0] { AvNine = 9, AvFour = 4 } narrow;
endclass

// A class of a module extends a class of the instance's parameters.
// A parameter written without a type has the type of its value (6.20.2).
class AvUntyped #(parameter U = 5'd17, parameter signed G = 4'hf);
  rand int z, y;
  constraint c { z == U; y == G; }
  static function int width(); return $bits(U) * 100 + $bits(G); endfunction
  static function int half(); return {(U + U) >> 1}; endfunction
  static function int sign(); return G; endfunction
endclass

// 6.20.2, 8.25: two values equal in number but not in type are two specializations.
class AvValueTyped #(parameter U = 1);
  static int n;
  bit [$bits(U)-1:0] v;
  static function int width(); return $bits(U); endfunction
  static function int below(); return U < 0; endfunction
  static function int half(); return U / 2; endfunction
  bit [U + 5'd20:0] sum;
endclass

class AvSigned #(parameter signed U = 1);
  static int n;
  static function int below(); return U < 0; endfunction
endclass

class AvUnsigned #(parameter unsigned U = 1);
  static int n;
  static function int below(); return U < 0; endfunction
endclass

// 11.8.1: the comparison with an unsigned parameter is unsigned.
class AvBounds #(parameter W = 4'd6, parameter byte LO = -4);
  rand int a;
  constraint c { a >= LO; a < W; }
endclass

class AvEqual #(parameter U = 32'hfffffff0);
  rand bit [63:0] a;
  constraint c { a == U; }
endclass

// 11.6.1: an operator is computed in the width of the comparison it is in.
class AvOperators #(parameter U = 4'd3);
  rand bit [31:0] inverted, sum;
  rand bit [3:0] n;
  constraint c { inverted == ~U; n == 14; sum == U + n; }
endclass

module av_instance #(parameter int A = 1, parameter N = 4'd9);
  class U #(parameter V = N);
    static function int width(); return $bits(V); endfunction
  endclass
  class H extends AvBase #(A * 2);
    function int hr(); return B + A; endfunction
  endclass
  class M extends H;
  endclass
  H h = new;
  M m = new;
  initial begin
    #A;
    if (h.r() != A * 2 || h.q != A * 2 || h.hr() != A * 3 || h.s() != A * 4 || m.r() != A * 2 || H::s() != A * 4)
      $fatal(1, "a base of instance %0d read %0d %0d %0d %0d %0d %0d", A, h.r(), h.q, h.hr(), h.s(), m.r(), H::s());
    if (U#()::width() != 4) $fatal(1, "a parameter bound to an untyped one of the instance has %0d bits", U#()::width());
  end
endmodule

module av_checks;
  AvUntyped#() plain = new;
  AvValueTyped#(5'd17) sized = new;
  AvBounds#() bounds = new;
  AvEqual#() equal = new;
  AvEqual#(8'shf0) equal_signed = new;
  AvEqual#(8'hf0) equal_unsigned = new;
  AvEqual#(100'd99) equal_wide = new;
  AvOperators#() operators = new;
  av_instance a1();
  av_instance #(5) a5();
  av_instance #(7) a7();
  initial begin
    if (AvLong#(AvPkg::NARROW)::f() != 1 || AvLong#(AvPkg::SIGNED)::f() != -1 || AvLong#(AvPkg::WIDE)::f() != 64'd2147483648)
      $fatal(1, "a package constant as an actual read %0d %0d %0d", AvLong#(AvPkg::NARROW)::f(),
          AvLong#(AvPkg::SIGNED)::f(), AvLong#(AvPkg::WIDE)::f());
    if (AvPacked#()::joined::f() != 85 || AvPacked#()::bits::f() != 4 || AvPacked#()::inverted::f() != -6
        || AvPacked#()::mixed::f() != 511 || AvPacked#()::sum::f() != 150 || AvPacked#()::part::f() != 2)
      $fatal(1, "an actual of packed parameter defaults read %0d %0d %0d %0d %0d %0d", AvPacked#()::joined::f(),
          AvPacked#()::bits::f(), AvPacked#()::inverted::f(), AvPacked#()::mixed::f(), AvPacked#()::sum::f(), AvPacked#()::part::f());
    if (AvPacked#(7, 2, 100)::joined::f() != 119 || AvPacked#(7, 2, 100)::inverted::f() != -8
        || AvPacked#(7, 2, 100)::mixed::f() != 258 || AvPacked#(7, 2, 100)::sum::f() != 100 || AvPacked#(7, 2, 100)::part::f() != 3)
      $fatal(1, "an actual of packed parameters of three widths read %0d %0d %0d %0d %0d", AvPacked#(7, 2, 100)::joined::f(),
          AvPacked#(7, 2, 100)::inverted::f(), AvPacked#(7, 2, 100)::mixed::f(), AvPacked#(7, 2, 100)::sum::f(), AvPacked#(7, 2, 100)::part::f());
    if (AvOverflow#()::t::p() != 64'd2147483648 || AvOverflow#()::t::b() != -1 || AvOverflow#()::t::n() != 15)
      $fatal(1, "an actual evaluated in its parameter's type read %0d %0d %0d", AvOverflow#()::t::p(),
          AvOverflow#()::t::b(), AvOverflow#()::t::n());
    if (AvOverflow#()::u::p() != 64'd2147483648 || AvOverflow#()::u::b() != -1 || AvOverflow#()::u::n() != 15)
      $fatal(1, "a named actual evaluated in its parameter's type read %0d %0d %0d", AvOverflow#()::u::p(),
          AvOverflow#()::u::b(), AvOverflow#()::u::n());
    if (AvTyped#(.N(1))::up() != 1 || AvTyped#(.N(17))::up() != 2 || AvTyped#(.N(4'd1))::up() != 3 || AvTyped#(.N(2))::up() != 1)
      $fatal(1, "actuals equal after conversion are not one specialization");
    if (AvUntyped#()::width() != 504 || AvUntyped#()::half() != 1 || AvUntyped#()::sign() != -1
        || AvUntyped#(9'd300, 3'sd2)::width() != 903 || AvUntyped#(40'hff00000000)::width() != 4004 || AvUntyped#(1)::width() != 3204)
      $fatal(1, "a parameter without a type read %0d %0d %0d %0d %0d %0d", AvUntyped#()::width(), AvUntyped#()::half(),
          AvUntyped#()::sign(), AvUntyped#(9'd300, 3'sd2)::width(), AvUntyped#(40'hff00000000)::width(), AvUntyped#(1)::width());
    if (plain.randomize() != 1 || plain.z != 17)
      $fatal(1, "a constraint on a parameter without a type solved %0d", plain.z);
    if (AvValueTyped#(8'shf0)::below() != 1 || AvValueTyped#(8'shf0)::half() != -8 || AvValueTyped#(8'hf0)::below() != 0
        || AvValueTyped#(AvPkg::SIGNED)::below() != 1)
      $fatal(1, "a parameter without a type has the wrong sign: %0d %0d %0d %0d", AvValueTyped#(8'shf0)::below(),
          AvValueTyped#(8'shf0)::half(), AvValueTyped#(8'hf0)::below(), AvValueTyped#(AvPkg::SIGNED)::below());
    if (AvValueTyped#(-1)::width() != 32 || AvValueTyped#(4'shf)::width() != 4 || AvValueTyped#(8'shff)::width() != 8 || $bits(sized.v) != 5)
      $fatal(1, "equal numbers of different widths have %0d %0d %0d %0d bits", AvValueTyped#(-1)::width(),
          AvValueTyped#(4'shf)::width(), AvValueTyped#(8'shff)::width(), $bits(sized.v));
    AvValueTyped#(-1)::n = 1; AvValueTyped#(4'shf)::n = 2; AvValueTyped#(8'shff)::n = 3; AvValueTyped#(32'hffffffff)::n = 4;
    if (AvValueTyped#(-1)::n != 1 || AvValueTyped#(4'shf)::n != 2 || AvValueTyped#(8'shff)::n != 3 || AvValueTyped#(32'hffffffff)::n != 4)
      $fatal(1, "values of different types share a specialization: %0d %0d %0d %0d", AvValueTyped#(-1)::n,
          AvValueTyped#(4'shf)::n, AvValueTyped#(8'shff)::n, AvValueTyped#(32'hffffffff)::n);
    if ($bits(sized.sum) != 6)
      $fatal(1, "a range added a parameter of 5 bits in another width: %0d", $bits(sized.sum));
    AvSigned#(4'hf)::n = 5; AvUnsigned#(4'hf)::n = 6;
    if (AvSigned#(4'shf)::n != 5 || AvUnsigned#(4'shf)::n != 6 || AvSigned#(4'hf)::below() != 1 || AvUnsigned#(-1)::below() != 0)
      $fatal(1, "a written signing without a range read %0d %0d %0d %0d", AvSigned#(4'shf)::n, AvUnsigned#(4'shf)::n,
          AvSigned#(4'hf)::below(), AvUnsigned#(-1)::below());
    repeat (50) if (bounds.randomize() != 1 || !(bounds.a >= -4 && bounds.a < 4'd6))
      $fatal(1, "a constraint compared with an unsigned parameter solved %0d", bounds.a);
    if (equal.randomize() != 1 || equal.a != 64'hfffffff0 || equal_signed.randomize() != 1 || equal_unsigned.randomize() != 1
        || equal_signed.a != 64'hf0 || equal_unsigned.a != 64'hf0)
      $fatal(1, "a constraint read parameters of different types as %0h %0h %0h", equal.a, equal_signed.a, equal_unsigned.a);
    if (equal_wide.randomize() != 1 || equal_wide.a != 99)
      $fatal(1, "a constraint read a parameter of 100 bits as %0d", equal_wide.a);
    if (operators.randomize() != 1 || operators.inverted != 32'hfffffffc || operators.sum != 17)
      $fatal(1, "a constraint computed operators of a narrow parameter as %0h %0d", operators.inverted, operators.sum);
    if (!AvContext#()::ok()) $fatal(1, "a default does not take the width of its parameter");
    if (AvShift#()::f() != 2147483644 || AvCast#()::f() != -1)
      $fatal(1, "a default of 32-bit operands read %0d %0d", AvShift#()::f(), AvCast#()::f());
    if (!AvCalled#()::ok()) $fatal(1, "a class function call in a default has another width");
    if (AvText#()::f() != 10 || AvText#("b")::f() != 1 || AvText#("ab")::f() != 1 || AvText#("aa")::f() != 0)
      $fatal(1, "a string comparison in a default read %0d %0d %0d %0d", AvText#()::f(), AvText#("b")::f(),
          AvText#("ab")::f(), AvText#("aa")::f());
    if (AvThrough#()::t::r() != 4.5 || AvThrough#(3.0)::t::r() != 6.5 || AvThrough#(1.0, "k")::text_t::m() != "kxx")
      $fatal(1, "a real or string actual through a typedef read %g %g %s", AvThrough#()::t::r(),
          AvThrough#(3.0)::t::r(), AvThrough#(1.0, "k")::text_t::m());
    if (AvDerived::I::J#(4)::f() != 504 || AvDerived::I::J#()::f() != 501 || AvGrand::I::J#(.W(6))::f() != 506
        || AvDerived::I::j8::f() != 508)
      $fatal(1, "an inherited nested class read %0d %0d %0d %0d", AvDerived::I::J#(4)::f(), AvDerived::I::J#()::f(),
          AvGrand::I::J#(.W(6))::f(), AvDerived::I::j8::f());
    if (AvOuter#(7)::I::own() != 704 || AvOuter#(7)::I::other() != 504)
      $fatal(1, "a nested class named in a specialization read %0d %0d", AvOuter#(7)::I::own(), AvOuter#(7)::I::other());
  end
  initial begin : random_enumerations
    automatic AvRandom #(av_negative_t) negative = new;
    automatic AvRandom #(av_long_t) long = new;
    automatic AvRandom #(av_wide_t) wide = new;
    automatic AvEnums own = new;
    automatic int outside[4];
    repeat (40) begin
      void'(negative.randomize());
      void'(long.randomize());
      void'(wide.randomize());
      void'(own.randomize());
      if (!(negative.x inside {AvNegative, AvNext, AvAfter}) || !(negative.q[1] inside {AvNegative, AvNext, AvAfter})) outside[0]++;
      if (!(long.x inside {AvLowest, AvOne})) outside[1]++;
      if (!(wide.x inside {AvAllOnes, AvFive}) || !(wide.q[0] inside {AvAllOnes, AvFive})) outside[2]++;
      if (!(own.e inside {AvNegative, AvNext, AvAfter}) || !(own.l inside {AvLowest, AvOne}) || !(own.u inside {AvAllOnes, AvFive})
          || !(int'(own.unnamed) inside {2, 3}) || !(int'(own.narrow) inside {9, 4})) outside[3]++;
    end
    if (outside[0] != 0 || outside[1] != 0 || outside[2] != 0 || outside[3] != 0)
      $fatal(1, "random enumeration values outside the type: %0d %0d %0d %0d", outside[0], outside[1], outside[2], outside[3]);
  end
endmodule

module top;
  import cm_k::*;
  av_checks av();
  localparam int CmA = 30;
  localparam int iw = 60;
  typedef cm_u_t cm_mu_t;
  cm_sub #(5) u5();
  cm_sub #(6) u6();
  sp_sub #(4) sp4();
  sp_sub #(6) sp6();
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
  localparam int OwW = 40;
  // A static member selected through a typedef that a class declares or
  // inherits (`E::c_t::f()`, `D#(5)::c_t::f()`, 8.23, 8.25.1) is that of the
  // class the typedef names in the specialization it is selected from,
  // whatever its actuals' names denote where the selection is written.
  initial begin : typedef_owners_elsewhere
    localparam int W = 41;
    localparam int N = OwE::c_t::N;
    automatic OwC #(5) h;
    automatic int o;
    automatic OwR #(5, logic [6:0]) r = new;
    automatic OwR rd = new;
    automatic OwS sr = new;
    if (OwD#(5)::c_t::f() != 5 || OwD#(5)::c_t::s != 5 || OwD#(OwW)::c_t::f() != 40 || OwD#()::c_t::f() != 3 || ow_d::c_t::f() != 5)
      $fatal(1, "a typedef selected from a specialization names another class: %0d %0d %0d %0d %0d", OwD#(5)::c_t::f(), OwD#(5)::c_t::s, OwD#(OwW)::c_t::f(), OwD#()::c_t::f(), ow_d::c_t::f());
    if (OwE::c_t::f() != 5 || OwE::c_t::s != 5 || N != 5 || OwE::r() != 5 || OwG#(2)::c_t::f() != 3)
      $fatal(1, "a typedef a class inherits names another class: %0d %0d %0d %0d %0d", OwE::c_t::f(), OwE::c_t::s, N, OwE::r(), OwG#(2)::c_t::f());
    if (OwP::c_t::f() != 3 || OwP::plain() != 3 || OwP::scoped() != 3)
      $fatal(1, "a typedef inherited from the default specialization names another class: %0d %0d %0d", OwP::c_t::f(), OwP::plain(), OwP::scoped());
    if (OwK#(5)::plain() != 6 || OwK#(5)::scoped() != 6 || OwK#(5)::c_t::f() != 6 || OwKK::c_t::f() != 6)
      $fatal(1, "a typedef inherited through the class's own parameter names another class: %0d %0d %0d %0d", OwK#(5)::plain(), OwK#(5)::scoped(), OwK#(5)::c_t::f(), OwKK::c_t::f());
    if (OwT#(5)::plain() != 5 || OwT#(5)::scoped() != 5 || OwT#()::scoped() != 3 || OwT#(5)::empty() != 3 || OwT#(5)::handle() != 5 || OwT#(5)::member() != 5 || OwT#(5)::constant() != 5)
      $fatal(1, "a class's own typedef took a name of the method: %0d %0d %0d %0d %0d %0d %0d", OwT#(5)::plain(), OwT#(5)::scoped(), OwT#()::scoped(), OwT#(5)::empty(), OwT#(5)::handle(), OwT#(5)::member(), OwT#(5)::constant());
    if (OwO#(5)::I::f() != 5 || OwQ#(5)::I::J::f() != 5 || OwO#(5)::I::c_t::f() != 5 || OwO#(5)::r() != 5)
      $fatal(1, "a nested class lost the specialization it is selected from: %0d %0d %0d %0d", OwO#(5)::I::f(), OwQ#(5)::I::J::f(), OwO#(5)::I::c_t::f(), OwO#(5)::r());
    if (OwO#()::I::f() != 3 || OwN#(OwO#(5))::f() != 5 || OwN#(OwO#(5))::g() != 5)
      $fatal(1, "a nested class is another enclosing specialization's: %0d %0d %0d", OwO#()::I::f(), OwN#(OwO#(5))::f(), OwN#(OwO#(5))::g());
    if (OwA::I::c_t::f() != 3 || OwB::I::c_t::f() != 3)
      $fatal(1, "a typedef of a nested class names another class: %0d %0d", OwA::I::c_t::f(), OwB::I::c_t::f());
    if (r.made() != 5 || r.inner() != 7 || r.bits() != 7 || rd.made() != 3 || rd.bits() != 32)
      $fatal(1, "a handle of a nested class is another enclosing specialization's: %0d %0d %0d %0d %0d", r.made(), r.inner(), r.bits(), rd.made(), rd.bits());
    if (sr.own() != 5 || OwS::f() != 5 || OwS::g() != 5)
      $fatal(1, "an inherited nested class is another enclosing specialization's: %0d %0d %0d", sr.own(), OwS::f(), OwS::g());
    if (OwH#()::r() != 5)
      $fatal(1, "a typedef selected from a type parameter names another class: %0d", OwH#()::r());
    h = OwE::c_t::new;
    OwE::c_t::t(o);
    if (h.g() != 5 || o != 5)
      $fatal(1, "a constructor or task selected through a typedef is another class's: %0d %0d", h.g(), o);
  end
  // Which specialization a class selection names (IEEE 1800-2023 6.18, 8.13,
  // 8.23, 8.25, 8.25.1, 13.5.3, 20.6.2, 23.9).
  initial begin : class_selections
    automatic SpE e = new;
    automatic SpH #(5) h5 = new;
    automatic SpG g = new;
    automatic SpRandom #(sp_en) r = new;
    automatic int outside = 0;
    if (sp_nd::f() !== 4)
      $fatal(1, "a typedef of a class without defaults read %0d", sp_nd::f());
    if (SpInit#(5)::s !== 5)
      $fatal(1, "a static initialized by its class's function read %0d", SpInit#(5)::s);
    if ($bits(SpO#(5)::I::w_t) !== 5 || $bits(SpE::I::w_t) !== 5)
      $fatal(1, "a nested class's typedef has %0d %0d bits", $bits(SpO#(5)::I::w_t), $bits(SpE::I::w_t));
    if (SpO#(5)::I::c_t::f() !== 5 || SpE::I::c_t::f() !== 5)
      $fatal(1, "a typedef of a nested class selected %0d %0d", SpO#(5)::I::c_t::f(), SpE::I::c_t::f());
    if (SpO#(2)::five() !== 5)
      $fatal(1, "O#(5)::I in the body of O#(2) selected %0d", SpO#(2)::five());
    if (SpO#(4)::S#(8)::f() !== 8 || SpO#(4)::S#()::f() !== 7)
      $fatal(1, "a nested parameter of the outer one's name read %0d %0d", SpO#(4)::S#(8)::f(), SpO#(4)::S#()::f());
    if (e.made() !== 5)
      $fatal(1, "an inherited nested class lost to one of the compilation unit: %0d", e.made());
    if (h5.a() !== 5 || h5.b() !== 5 || h5.c() !== 5 || h5.d() !== 5 || g.a() !== 6 || g.e() !== 6)
      $fatal(1, "a static through a method's result read %0d %0d %0d %0d %0d %0d", h5.a(), h5.b(), h5.c(), h5.d(), g.a(), g.e());
    if (SpH#(5)::preset() !== 55 || SpG::preset() !== 66 || SpG::preset(1) !== 16)
      $fatal(1, "a default argument read %0d %0d %0d", SpH#(5)::preset(), SpG::preset(), SpG::preset(1));
    if (SpDefault#()::e() !== 1 || SpDefault#()::z() !== 6 || SpDefault#(5)::z() !== 5 || sp_default::z() !== 6)
      $fatal(1, "a parameter default read %0d %0d %0d %0d", SpDefault#()::e(), SpDefault#()::z(), SpDefault#(5)::z(), sp_default::z());
    if (SpDefault#()::m() != "dx" || SpDefault#(6, "k")::m() != "kx")
      $fatal(1, "a string parameter default read %s %s", SpDefault#()::m(), SpDefault#(6, "k")::m());
    repeat (20) begin
      void'(r.randomize());
      if (!(int'(r.x) inside {0, 1, 2})) outside++;
    end
    if (outside != 0)
      $fatal(1, "a random property of an enumeration type actual left it %0d times", outside);
    #1;
    if (sp4.direct !== 5 || sp6.direct !== 7)
      $fatal(1, "a class actual of an instance parameter read %0d %0d", sp4.direct, sp6.direct);
    if (sp4.through !== 5 || sp6.through !== 7)
      $fatal(1, "a type actual of an instance parameter read %0d %0d", sp4.through, sp6.through);
    if (sp4.nested !== 704 || sp6.nested !== 706 || sp4.counted !== 11 || sp6.counted !== 13)
      $fatal(1, "a class nested in an instance's class read %0d %0d %0d %0d", sp4.nested, sp6.nested, sp4.counted, sp6.counted);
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
