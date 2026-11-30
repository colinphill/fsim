// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 12.7.3, 7.8.2-7.8.4, 26.3: a foreach over an associative
// array iterates its indices in index order with a loop variable of the index
// type, here for collections of a package (named through a wildcard import)
// and of a package class: int, byte, bit [3:0], shortint, a typedef of a
// packed vector and an enumeration (F-K-SV44: the bounded form was taken,
// FSIM-ELAB-SVQUERY-003). Values verified on Vivado xsim 2025.2.1.
package assoc_pkg;
  typedef enum {RED, GREEN, BLUE} color_t;
  typedef bit [7:0] byte_key_t;
  class store;
    int by_int[int];
    int by_byte[byte];
    int by_bits[bit [3:0]];
    int by_enum[color_t];
    int by_td[byte_key_t];
    int by_signed[shortint];
  endclass
  int pkg_by_int[int];
endpackage
import assoc_pkg::*;
module top;
  string seen;
  initial begin
    static store st = new;
    color_t c;
    st.by_int[-3] = 1; st.by_int[7] = 2;
    st.by_byte[-1] = 3; st.by_byte[5] = 4;
    st.by_bits[4'hf] = 5; st.by_bits[4'h2] = 6;
    st.by_enum[BLUE] = 7; st.by_enum[RED] = 8;
    st.by_td[8'hff] = 9; st.by_td[8'h01] = 10;
    st.by_signed[-300] = 11; st.by_signed[2] = 12;
    pkg_by_int[9] = 13; pkg_by_int[-9] = 14;
    foreach (st.by_int[k]) seen = {seen, $sformatf("I%0d=%0d ", k, st.by_int[k])};
    foreach (st.by_byte[k]) seen = {seen, $sformatf("B%0d=%0d ", k, st.by_byte[k])};
    foreach (st.by_bits[k]) seen = {seen, $sformatf("T%0d=%0d ", k, st.by_bits[k])};
    foreach (st.by_enum[k]) begin c = k; seen = {seen, $sformatf("E%s=%0d ", c.name(), st.by_enum[k])}; end
    foreach (st.by_td[k]) seen = {seen, $sformatf("D%0d=%0d ", k, st.by_td[k])};
    foreach (st.by_signed[k]) seen = {seen, $sformatf("S%0d=%0d ", k, st.by_signed[k])};
    foreach (pkg_by_int[k]) seen = {seen, $sformatf("P%0d=%0d ", k, pkg_by_int[k])};
    if (seen == "I-3=1 I7=2 B-1=3 B5=4 T2=6 T15=5 ERED=8 EBLUE=7 D1=10 D255=9 S-300=11 S2=12 P-9=14 P9=13 ")
      $display("PASS");
    else
      $display("FAIL seen '%s'", seen);
  end
endmodule
