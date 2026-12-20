// fsim: top=sv_library_class_typedefs std=2017 before=sv_library_class_typedefs_source.sv.in
// SPDX-License-Identifier: Apache-2.0
// A typedef of a class a package declares names that class and its
// specialization for a module's variables too (IEEE 1800-2017 6.18, 8.25,
// 26.3), also when a forward declaration precedes it (6.18); a method called
// without arguments needs no parentheses (13.5.5). The package
// is compiled before this file.
module sv_library_class_typedefs;
  import sv_library_class_typedefs_pkg::*;
  // Module variables named by class typedefs of a package.
  pool_t pooled = new("ab");
  sv_library_class_typedefs_pkg::pool_t scoped = new("abc");
  plain_t plain = new("abcd");
  initial begin
    item base;
    holder held;
    held = new;
    base = pooled;
    if (pooled.name != "ab" || pooled.size != 2 || scoped.name != "abc"
        || plain.name != "abcd" || pooled.kept.name != "ab-kept")
      $display("FAIL properties: %s %s %s", pooled.name, scoped.name, plain.name);
    // A method without arguments needs no parentheses.
    else if (base.full != "pool.ab" || plain.full != "item.abcd" || base.scaled != 6
        || pooled.kept.full != "item.ab-kept" || $bits(base.scaled) != 32)
      $display("FAIL calls: %s %s %0d", base.full, plain.full, base.scaled);
    else if (held.length() != 5)
      $display("FAIL forward: %0d", held.length());
    else
      $display("PASS");
  end
endmodule
