// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.12.1, 7.4, 7.8, 8.4: the array locator methods of a
// queue held by an object (`st.q.find_index with (...)`, F-K-SV47) and a
// string element of a container held by an object (`st.names[7] = "seven"`,
// F-K-SV48). IEEE 1800-2023 8.23, 26.3, 6.19.5: a typedef of a class of a
// package named `pkg::C::t`, with its enumeration methods and as an
// associative index type (F-K-SV49). Values verified on Vivado xsim
// 2025.2.1.
package scoped_pkg;
  class store;
    typedef enum {LOW, MID, HIGH} level_t;
    int q[$];
    string names[int];
    string sq[$];
    string fixed_names[2];
    int by_level[level_t];
  endclass
endpackage
module top;
  string seen;
  initial begin
    static scoped_pkg::store st = new;
    static scoped_pkg::store::level_t v = scoped_pkg::store::HIGH;
    scoped_pkg::store::level_t w;
    int r[$];
    int m[$];
    st.q = '{3, 8, 1, 8};
    r = st.q.find_index with (item == 8);
    seen = {seen, $sformatf("K%0d,%0d ", r[0], r[1])};
    r = st.q.find with (item > 2);
    seen = {seen, $sformatf("F%0d:%0d ", r.size(), r[0])};
    m = st.q.min();
    seen = {seen, $sformatf("M%0d ", m[0])};
    st.names[7] = "seven";
    st.sq.push_back("a");
    st.sq[0] = "x";
    st.fixed_names[1] = "one";
    seen = {seen, $sformatf("N%s,%s,%s ", st.names[7], st.sq[0], st.fixed_names[1])};
    w = v.prev();
    seen = {seen, $sformatf("E%s,%s,%0d ", v.name(), w.name(), v.num())};
    st.by_level[scoped_pkg::store::HIGH] = 5;
    st.by_level[scoped_pkg::store::LOW] = 6;
    foreach (st.by_level[k]) begin
      w = k;
      seen = {seen, $sformatf("L%s=%0d ", w.name(), st.by_level[k])};
    end
    if (seen == "K1,3 F3:3 M1 Nseven,x,one EHIGH,MID,3 LLOW=6 LHIGH=5 ")
      $display("PASS");
    else
      $display("FAIL seen '%s'", seen);
  end
endmodule
