// fsim: top=sv_class_override_specialization_arms
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2017 8.20, 8.25: a virtual call through a handle of one class
// specialization dispatches only to overrides of classes derived from that
// specialization. sv_cosa_string_pool #(T) derives from
// sv_cosa_pool #(string, T), never from sv_cosa_pool #(int, int); its
// override of get, whose body indexes with a string, is no arm of a call
// through an sv_cosa_pool #(int, int) handle.
// Expected values from the LRM and Vivado xsim 2025.2.1.
class sv_cosa_pool #(type K = int, type T = int);
  T pool[K];
  virtual function T get(K key);
    if (!pool.exists(key)) pool[key] = 9;
    return pool[key];
  endfunction
endclass

class sv_cosa_string_pool #(type T = int) extends sv_cosa_pool #(string, T);
  virtual function T get(string key);
    if (!pool.exists(key)) pool[key] = 4;
    return pool[key] + key.len();
  endfunction
endclass

module sv_class_override_specialization_arms;
  initial begin
    static sv_cosa_pool #(int, int) p = new;
    static sv_cosa_string_pool #(int) s = new;
    static sv_cosa_pool #(string, int) b = s;
    int got, via_base;
    got = p.get(3);
    via_base = b.get("ab");
    if (got == 9 && p.pool.num() == 1 && via_base == 6)
      $display("PASS");
    else
      $display("FAIL got=%0d num=%0d via_base=%0d", got, p.pool.num(), via_base);
  end
endmodule
